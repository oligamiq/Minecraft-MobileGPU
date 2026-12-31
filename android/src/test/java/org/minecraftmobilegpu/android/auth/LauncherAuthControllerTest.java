package org.minecraftmobilegpu.android.auth;

import mobilegpu.auth.DeviceFlow;
import java.net.URI;
import java.util.*;

public final class LauncherAuthControllerTest {
    static void check(boolean v){if(!v)throw new AssertionError();}
    static final class Scheduler implements LauncherAuthController.Worker {
        final Queue<Runnable> q=new ArrayDeque<>();
        public void schedule(Runnable r,long delay){q.add(r);}
        void one(){check(!q.isEmpty());q.remove().run();}
        void drain(){while(!q.isEmpty())one();}
    }
    static final class Sink implements LauncherAuthController.PublicSink {
        final List<String> events=new ArrayList<>();
        boolean rejectChallenge;
        public boolean status(long gen,LauncherAuthController.Status status){events.add(gen+":"+status);return true;}
        public boolean challenge(long gen,DeviceFlow.PublicChallenge c){events.add(gen+":challenge:"+c.userCode+":"+c.verificationUri);return !rejectChallenge;}
    }
    static final class Fixture {
        final Scheduler worker=new Scheduler();final Sink sink=new Sink();
        final long[] time={1000};int open,close,commit,discard,prepare,requests;
        Runnable duringStart,duringPoll,duringPrepare;
        boolean save=true;
        LauncherAuthController create(boolean gate){
            return new LauncherAuthController(gate,worker,()->{
                open++;
                DeviceFlow f=new DeviceFlow(()->time[0],(uri,form)->{
                    requests++;
                    if(uri.getPath().endsWith("devicecode")){
                        if(duringStart!=null)duringStart.run();
                        Map<String,Object> m=new HashMap<>();
                        m.put("device_code","private-device-code");
                        m.put("user_code","AB-CD");m.put("verification_uri","https://www.microsoft.com/link");
                        m.put("expires_in",60);m.put("interval",1);return m;
                    }
                    if(duringPoll!=null)duringPoll.run();
                    Map<String,Object> m=new HashMap<>();
                    m.put("access_token","private-access");m.put("refresh_token","private-refresh");
                    return m;
                },"00000000-0000-0000-0000-000000000000","fake.scope",true);
                return LauncherAuthController.deviceFlowAttempt(f,()->close++);
            },(tokens,current)->{
                prepare++;check(tokens.accessToken.equals("private-access"));
                if(duringPrepare!=null)duringPrepare.run();
                return new LauncherAuthController.Candidate(){
                    public boolean commitVerifiedAccount(){commit++;return save;}
                    public void close(){discard++;}
                };
            },sink);
        }
        void start(LauncherAuthController c,long gen){
            c.sessionOpened(gen);check(c.pcStart(gen));check(!c.pcStart(gen+1));check(c.armLocally(gen));
            check(!c.pcStart(gen));worker.one();time[0]+=2000;
        }
    }
    public static void main(String[] args){
        Fixture blocked=new Fixture();LauncherAuthController b=blocked.create(false);
        b.sessionOpened(1);check(!b.armLocally(1)&&b.pcStart(1));check(blocked.open==0);
        b.close();

        Fixture ok=new Fixture();LauncherAuthController c=ok.create(true);
        ok.start(c,10);
        check(ok.sink.events.contains("10:challenge:AB-CD:https://www.microsoft.com/link"));
        check(ok.commit==0);
        ok.worker.one();
        check(ok.prepare==1&&ok.commit==1&&ok.discard==1&&ok.close==1);
        check(ok.sink.events.equals(Arrays.asList("10:WAITING_LOCAL_ARM","10:challenge:AB-CD:https://www.microsoft.com/link","10:BROWSER","10:VERIFYING","10:COMPLETE"))&&!c.pcStart(10));
        for(String event:ok.sink.events)check(!event.contains("private-"));
        c.close();

        Fixture stale=new Fixture();LauncherAuthController d=stale.create(true);
        stale.duringStart=()->d.sessionClosed(20);
        d.sessionOpened(20);check(d.armLocally(20)&&d.pcStart(20));
        stale.worker.drain();check(stale.close==1&&stale.prepare==0&&stale.commit==0);
        for(String event:stale.sink.events)check(!event.contains(":challenge:"));
        d.sessionOpened(21);check(d.pcStart(21));check(stale.open==1);

        Fixture cancel=new Fixture();LauncherAuthController e=cancel.create(true);
        cancel.start(e,30);cancel.duringPoll=()->e.pcCancel(30);
        cancel.worker.drain();check(cancel.prepare==0&&cancel.commit==0&&cancel.close==1);
        check(cancel.sink.events.contains("30:CANCELLED"));

        Fixture verify=new Fixture();LauncherAuthController g=verify.create(true);
        verify.start(g,40);verify.duringPrepare=()->{g.sessionClosed(40);g.sessionOpened(41);};
        verify.worker.drain();check(verify.prepare==1&&verify.commit==0&&verify.discard==1);
        check(!verify.sink.events.contains("40:COMPLETE")&&g.pcStart(41)&&verify.open==1);

        Fixture noConsent=new Fixture();LauncherAuthController n=noConsent.create(true);
        n.sessionOpened(45);check(n.armLocally(45));n.cancelLocally(45);check(n.pcStart(45));
        check(noConsent.open==0&&noConsent.sink.events.equals(Arrays.asList("45:WAITING_LOCAL_ARM")));
        n.pcCancel(45);check(noConsent.sink.events.contains("45:CANCELLED")&&!n.armLocally(45));

        Fixture rejected=new Fixture();LauncherAuthController r=rejected.create(true);
        rejected.sink.rejectChallenge=true;r.sessionOpened(46);check(r.armLocally(46)&&r.pcStart(46));
        rejected.worker.drain();check(rejected.open==1&&rejected.close==1&&rejected.prepare==0);
        check(!rejected.sink.events.contains("46:BROWSER"));

        Fixture badSave=new Fixture();LauncherAuthController h=badSave.create(true);
        badSave.save=false;badSave.start(h,50);badSave.worker.drain();
        check(badSave.commit==1&&badSave.sink.events.contains("50:ERROR")&&!badSave.sink.events.contains("50:COMPLETE"));
        System.out.println("LauncherAuthControllerTest PASS");
    }
}
