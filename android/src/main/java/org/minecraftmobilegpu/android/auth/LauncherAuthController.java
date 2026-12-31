package org.minecraftmobilegpu.android.auth;

import mobilegpu.auth.AuthChallengeCodec;
import mobilegpu.auth.DeviceFlow;
import java.util.Objects;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Launcher-only authorization coordinator. The game transport must never use this
 * class. A reviewed registration gate, exact live USB generation, one explicit
 * PC request and one local consent are all required before opening an OAuth attempt.
 * No WebView, token transfer, arbitrary URL, or ownership shortcut.
 */
public final class LauncherAuthController implements AutoCloseable {
    public enum Status {
        WAITING_LOCAL_ARM(false,0), BROWSER(false,1), VERIFYING(false,2),
        COMPLETE(true,0), DENIED(true,1), EXPIRED(true,2), CANCELLED(true,3),
        UNAVAILABLE(true,4), ERROR(true,4);
        private final boolean terminal;private final int code;
        Status(boolean t,int c){terminal=t;code=c;}
        public boolean terminal(){return terminal;}
        public int code(){return code;}
    }
    /** Must enqueue without blocking; exact-generation rejection closes auth session. */
    public interface PublicSink {
        boolean challenge(long generation,DeviceFlow.PublicChallenge challenge);
        boolean status(long generation,Status status);
    }
    /** Caller owns a background scheduled executor; never perform work on UI/USB reader. */
    public interface Worker { void schedule(Runnable task,long delayMillis); }
    public interface Attempt extends AutoCloseable {
        DeviceFlow.PublicChallenge start();
        DeviceFlow.LocalTokens poll();
        DeviceFlow.State state();
        @Override void close();
    }
    public interface Factory { Attempt open() throws Exception; }
    public interface CurrentAttempt { boolean valid(); }
    /** Android-local account chain; no writes during prepare. Must honor cancellation. */
    public interface AccountPipeline {
        Candidate prepare(DeviceFlow.LocalTokens tokens,CurrentAttempt current) throws Exception;
    }
    /**
     * Candidate represents a downstream XBL/XSTS/Minecraft/ownership-verified
     * result, not OAuth success. commit must save that account atomically, and
     * return true only on successful verified local save; no network in commit.
     * close discards any uncommitted state and clears sensitive references.
     */
    public interface Candidate extends AutoCloseable {
        boolean commitVerifiedAccount() throws Exception;
        @Override void close();
    }
    private static final class Pending {
        final long generation;
        Attempt provider;
        Pending(long g){generation=g;}
    }
    private final boolean registrationVerified;
    private final Worker worker;
    private final Factory factory;
    private final AccountPipeline accounts;
    private final PublicSink sink;
    private long session,lastGeneration;
    private boolean armed,requested,used,closed;
    private Pending current;

    public LauncherAuthController(boolean registrationVerified,Worker worker,Factory factory,AccountPipeline accounts,PublicSink sink){
        this.registrationVerified=registrationVerified;this.worker=Objects.requireNonNull(worker);
        this.factory=Objects.requireNonNull(factory);this.accounts=Objects.requireNonNull(accounts);this.sink=Objects.requireNonNull(sink);
    }
    /** Trusted transport event after launcher-mode HELLO/nonce handshake, not a PC field. */
    public void sessionOpened(long generation){
        Attempt old;
        synchronized(this){
            if(closed||generation<=0||generation<=lastGeneration)return;
            old=invalidate();
            lastGeneration=generation;session=generation;used=false;
        }
        closeQuietly(old);
    }
    /** Local visible launcher consent for this exact approved accessory session. */
    public boolean armLocally(long generation){
        Pending launch=null;
        synchronized(this){
            if(!live(generation)||!registrationVerified||used||armed)return false;
            armed=true;
            if(requested)launch=consume();
        }
        if(launch!=null)scheduleStart(launch);
        return true;
    }
    /** Only one empty request from PC. It cannot arm or enable registration. */
    public boolean pcStart(long generation){
        Pending launch=null;
        synchronized(this){
            if(!live(generation)||used||requested)return false;
            requested=true;
            if(!registrationVerified){
                used=true;requested=false;armed=false;
                emit(generation,Status.UNAVAILABLE);
                return true;
            }
            if(armed)launch=consume();
            else if(!emit(generation,Status.WAITING_LOCAL_ARM)){used=true;requested=false;}
        }
        if(launch!=null)scheduleStart(launch);
        return true;
    }
    /** PC cancel or local cancel invalidates this attempt even during network/verification. */
    public void pcCancel(long generation){
        Attempt old;
        synchronized(this){
            if(!live(generation)||(!requested&&current==null))return;
            old=invalidate();used=true;emit(generation,Status.CANCELLED);
        }
        closeQuietly(old);
    }
    /** Local consent may be withdrawn before any PC request, without unsolicited result. */
    public void cancelLocally(long generation){
        Attempt old;
        synchronized(this){
            if(!live(generation))return;
            boolean pending=requested||current!=null;
            old=invalidate();
            if(pending){used=true;emit(generation,Status.CANCELLED);}
        }
        closeQuietly(old);
    }
    public void sessionClosed(long generation){
        Attempt old;
        synchronized(this){
            if(!live(generation))return;
            old=invalidate();session=0;used=true;
        }
        closeQuietly(old);
    }
    @Override public void close(){
        Attempt old;
        synchronized(this){if(closed)return;closed=true;old=invalidate();session=0;used=true;}
        closeQuietly(old);
    }
    private boolean live(long g){return !closed&&g>0&&session==g;}
    private synchronized boolean valid(Pending p){return current==p&&live(p.generation);}
    private Pending consume(){
        armed=false;requested=false;used=true;
        return current=new Pending(session);
    }
    /** Caller holds monitor. Invalidation precedes cancellation of external operations. */
    private Attempt invalidate(){
        Pending old=current;current=null;armed=false;requested=false;
        if(old==null)return null;
        Attempt provider=old.provider;old.provider=null;return provider;
    }
    private boolean emit(long g,Status s){
        try{return sink.status(g,s);}catch(RuntimeException e){return false;}
    }
    private void scheduleStart(Pending p){schedule(p,()->start(p),0);}
    private void schedule(Pending p,Runnable job,long delay){
        try{worker.schedule(()->{if(valid(p))job.run();},delay);}
        catch(RuntimeException e){finish(p,Status.ERROR);}
    }
    private void start(Pending p){
        Attempt provider;
        try{provider=Objects.requireNonNull(factory.open());}
        catch(Exception e){finish(p,Status.ERROR);return;}
        synchronized(this){
            if(!valid(p)){closeQuietly(provider);return;}
            p.provider=provider;
        }
        DeviceFlow.PublicChallenge c;
        try{
            c=provider.start();
            if(c==null){finish(p,terminal(provider.state()));return;}
            // Validate only the explicitly public challenge and bounded expiry.
            AuthChallengeCodec.encode(c);
            if(c.expiresInSeconds>3600){finish(p,Status.ERROR);return;}
        }catch(RuntimeException e){finish(p,Status.ERROR);return;}
        boolean sent;
        synchronized(this){
            if(!valid(p))return;
            try{sent=sink.challenge(p.generation,c)&&valid(p)&&emit(p.generation,Status.BROWSER);}
            catch(RuntimeException e){sent=false;}
        }
        if(!sent){finish(p,null);return;}
        schedule(p,()->poll(p),250);
    }
    private void poll(Pending p){
        Attempt provider;
        synchronized(this){if(!valid(p))return;provider=p.provider;}
        if(provider==null){finish(p,Status.ERROR);return;}
        DeviceFlow.LocalTokens tokens;
        DeviceFlow.State state;
        try{tokens=provider.poll();state=provider.state();}
        catch(RuntimeException e){finish(p,Status.ERROR);return;}
        if(!valid(p))return;
        if(tokens==null){
            if(state==DeviceFlow.State.WAITING)schedule(p,()->poll(p),250);
            else finish(p,terminal(state));
            return;
        }
        if(state!=DeviceFlow.State.TOKENS_RECEIVED){finish(p,Status.ERROR);return;}
        boolean sent;
        synchronized(this){if(!valid(p))return;sent=emit(p.generation,Status.VERIFYING);}
        if(!sent){finish(p,null);return;}
        verify(p,tokens);
    }
    private void verify(Pending p,DeviceFlow.LocalTokens tokens){
        Candidate candidate=null;
        try{
            if(!valid(p))return;
            candidate=accounts.prepare(tokens,()->valid(p));
            if(candidate==null){finish(p,Status.ERROR);return;}
            // Commit linearizes with local cancellation/session invalidation.
            // Do not place blocking account HTTP work in commit.
            Attempt old;
            synchronized(this){
                if(!valid(p))return;
                boolean saved=candidate.commitVerifiedAccount();
                if(!valid(p))return;
                old=invalidate();
                emit(p.generation,saved?Status.COMPLETE:Status.ERROR);
            }
            closeQuietly(old);
        }catch(Exception e){finish(p,Status.ERROR);}
        finally{if(candidate!=null)try{candidate.close();}catch(RuntimeException ignored){}}
    }
    private static Status terminal(DeviceFlow.State state){
        if(state==DeviceFlow.State.DENIED)return Status.DENIED;
        if(state==DeviceFlow.State.EXPIRED)return Status.EXPIRED;
        if(state==DeviceFlow.State.CANCELLED)return Status.CANCELLED;
        return Status.ERROR;
    }
    private void finish(Pending p,Status terminal){
        Attempt old;
        synchronized(this){
            if(!valid(p))return;
            old=invalidate();
            if(terminal!=null)emit(p.generation,terminal);
        }
        closeQuietly(old);
    }
    private static void closeQuietly(Attempt a){if(a!=null)try{a.close();}catch(RuntimeException ignored){}}
    /** Android adapter wraps a per-attempt DeviceFlow and its cancellable HTTPS transport. */
    public static Attempt deviceFlowAttempt(DeviceFlow flow,AutoCloseable http){
        Objects.requireNonNull(flow);Objects.requireNonNull(http);
        return new Attempt(){
            private final AtomicBoolean closed=new AtomicBoolean();
            public DeviceFlow.PublicChallenge start(){return flow.start(true);}
            public DeviceFlow.LocalTokens poll(){return flow.poll();}
            public DeviceFlow.State state(){return flow.state();}
            public void close(){if(closed.compareAndSet(false,true)){
                flow.cancel();try{http.close();}catch(Exception ignored){}
            }}
        };
    }
}
