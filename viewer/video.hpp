#pragma once
#include "wire.hpp"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}
#include <memory>
#include <string>
#include <cstring>

namespace mcpg::viewer {
struct DecodedFrame {int width,height;int64_t ptsUs;std::vector<uint8_t> rgba;};
inline void avcheck(int status,const char* operation){
    if(status>=0)return;
    char msg[AV_ERROR_MAX_STRING_SIZE]={};av_strerror(status,msg,sizeof(msg));throw std::runtime_error(std::string(operation)+": "+msg);
}
struct FreeContext{void operator()(AVCodecContext* p)const{avcodec_free_context(&p);}};
struct FreePacket{void operator()(AVPacket* p)const{av_packet_free(&p);}};
struct FreeFrame{void operator()(AVFrame* p)const{av_frame_free(&p);}};
struct FreeScale{void operator()(SwsContext* p)const{sws_freeContext(p);}};
class Decoder {
    VideoAssembler assembler_;
    std::unique_ptr<AVCodecContext,FreeContext> context_;
    std::unique_ptr<SwsContext,FreeScale> scaler_;
    int width_=0,height_=0;
    void receive(std::vector<DecodedFrame>& output){
        std::unique_ptr<AVFrame,FreeFrame> frame(av_frame_alloc());
        if(!frame)throw std::bad_alloc();
        for(;;){
            int status=avcodec_receive_frame(context_.get(),frame.get());
            if(status==AVERROR(EAGAIN)||status==AVERROR_EOF)return;
            avcheck(status,"video decode");
            require(frame->width==width_&&frame->height==height_,"decoder dimensions differ from VIDEO_CONFIG");
            require(output.size()<4,"too many frames per encoded access unit");
            DecodedFrame decoded{frame->width,frame->height,frame->best_effort_timestamp,{}};
            decoded.rgba.resize(std::size_t(width_)*height_*4);
            auto* sws=sws_getCachedContext(scaler_.release(),width_,height_,static_cast<AVPixelFormat>(frame->format),
                width_,height_,AV_PIX_FMT_RGBA,SWS_BILINEAR,nullptr,nullptr,nullptr);
            scaler_.reset(sws);if(!sws)throw std::runtime_error("pixel conversion setup failed");
            uint8_t* planes[]={decoded.rgba.data(),nullptr,nullptr,nullptr};int strides[]={width_*4,0,0,0};
            int rows=sws_scale(sws,frame->data,frame->linesize,0,height_,planes,strides);
            if(rows!=height_)throw std::runtime_error("pixel conversion incomplete");
            output.push_back(std::move(decoded));av_frame_unref(frame.get());
        }
    }
public:
    void reset(){assembler_.reset();context_.reset();scaler_.reset();width_=height_=0;}
    void configure(const Record& record){
        reset();require(record.type==VIDEO_CONFIG,"video config type");validate(record.type,record.payload);
        const auto* p=record.payload.data();width_=u16(p+2);height_=u16(p+4);
        const AVCodec* codec=avcodec_find_decoder(p[0]==1?AV_CODEC_ID_H264:AV_CODEC_ID_HEVC);
        if(!codec)throw std::runtime_error("FFmpeg decoder unavailable");
        std::unique_ptr<AVCodecContext,FreeContext> ctx(avcodec_alloc_context3(codec));
        if(!ctx)throw std::bad_alloc();
        ctx->width=width_;ctx->height=height_;ctx->max_pixels=int64_t(4096)*4096;
        ctx->pkt_timebase=AVRational{1,1000000};ctx->thread_count=1;
        auto extra=record.payload.size()-8;
        if(extra){
            ctx->extradata=static_cast<uint8_t*>(av_mallocz(extra+AV_INPUT_BUFFER_PADDING_SIZE));
            if(!ctx->extradata)throw std::bad_alloc();
            std::memcpy(ctx->extradata,p+8,extra);ctx->extradata_size=int(extra);
        }
        avcheck(avcodec_open2(ctx.get(),codec,nullptr),"open video decoder");
        context_=std::move(ctx);
    }
    std::vector<DecodedFrame> accept(const Record& r){
        require(context_!=nullptr,"missing VIDEO_CONFIG");
        auto encoded=assembler_.accept(r);
        if(!encoded)return {};
        return decodeFrame(*encoded);
    }
    // Session already assembles validated VIDEO_CHUNK records on the reader.
    std::vector<DecodedFrame> decodeFrame(const VideoFrame& encoded){
        require(context_!=nullptr,"missing VIDEO_CONFIG");
        require(!encoded.data.empty()&&encoded.data.size()<=MAX_FRAME&&encoded.ptsUs<=0x7fffffffffffffffULL,"encoded frame bounds");
        std::vector<DecodedFrame> output;
        std::unique_ptr<AVPacket,FreePacket> packet(av_packet_alloc());if(!packet)throw std::bad_alloc();
        avcheck(av_new_packet(packet.get(),int(encoded.data.size())),"video packet allocation");
        std::memcpy(packet->data,encoded.data.data(),encoded.data.size());packet->pts=int64_t(encoded.ptsUs);
        if(encoded.key)packet->flags|=AV_PKT_FLAG_KEY;
        int status=avcodec_send_packet(context_.get(),packet.get());
        if(status==AVERROR(EAGAIN)){receive(output);status=avcodec_send_packet(context_.get(),packet.get());}
        avcheck(status,"send video packet");receive(output);return output;
    }
};
} // namespace mcpg::viewer
