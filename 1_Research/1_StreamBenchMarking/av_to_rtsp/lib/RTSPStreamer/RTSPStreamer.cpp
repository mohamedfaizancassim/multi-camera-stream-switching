#include "RTSPStreamer.h"

RTSPStreamer::RTSPStreamer(const std::string& url, int w, int h, int fps, int sample_rate) 
    : width(w), height(h) {
    

    //Forcing UDP over RTSP
    AVDictionary* options=nullptr;
    av_dict_set(&options,"rtsp_transport","udp",0);
    av_dict_set(&options,"mtu","1400",0);
    // Allocate Output Context
    avformat_alloc_output_context2(&output_context,nullptr, "rtsp", url.c_str());

   
    // --- Video Setup ---
    const AVCodec* v_codec = avcodec_find_encoder(AV_CODEC_ID_H265); //Change Codec here. 
    video_stream = avformat_new_stream(output_context, nullptr);
    video_ctx = avcodec_alloc_context3(v_codec);
    video_ctx->width = width; video_ctx->height = height;
    video_ctx->pix_fmt = AV_PIX_FMT_YUV420P;
    video_ctx->time_base = {1, 90000};
    video_ctx->framerate = {fps, 1};
    video_ctx->max_b_frames=0; //For ultra low latency
    video_ctx->gop_size=fps; 
    av_opt_set(video_ctx->priv_data, "preset", "ultrafast", 0);
    av_opt_set(video_ctx->priv_data, "tune", "zerolatency", 0);
    avcodec_open2(video_ctx, v_codec, nullptr);
    avcodec_parameters_from_context(video_stream->codecpar, video_ctx);
    video_stream->time_base = video_ctx->time_base;

    // --- Audio Setup ---
    const AVCodec* a_codec = avcodec_find_encoder(AV_CODEC_ID_AAC);
    audio_stream = avformat_new_stream(output_context, nullptr);
    audio_ctx = avcodec_alloc_context3(a_codec);
    audio_ctx->sample_rate = sample_rate;
    audio_ctx->sample_fmt = AV_SAMPLE_FMT_FLTP;
    av_channel_layout_default(&audio_ctx->ch_layout, 1); // Mono
    audio_ctx->time_base = {1, sample_rate};
    avcodec_open2(audio_ctx, a_codec, nullptr);
    avcodec_parameters_from_context(audio_stream->codecpar, audio_ctx);
    audio_stream->time_base = audio_ctx->time_base;

    // Open Output
    avio_open2(&output_context->pb, url.c_str(), AVIO_FLAG_WRITE,nullptr,&options);
    av_dict_free(&options);
    avformat_write_header(output_context, nullptr);

    // Allocations
    sws_ctx = sws_getContext(width, height, AV_PIX_FMT_BGR24, width, height, AV_PIX_FMT_YUV420P, SWS_BICUBIC, nullptr, nullptr, nullptr);
    yuv_frame = av_frame_alloc();
    yuv_frame->format = AV_PIX_FMT_YUV420P; yuv_frame->width = width; yuv_frame->height = height;
    av_frame_get_buffer(yuv_frame, 0);

    audio_frame = av_frame_alloc();
    audio_frame->format = audio_ctx->sample_fmt;
    audio_frame->nb_samples = 1024; // AAC standard
    av_channel_layout_copy(&audio_frame->ch_layout, &audio_ctx->ch_layout);
    av_frame_get_buffer(audio_frame, 0);

    packet = av_packet_alloc();
}

bool RTSPStreamer::sendFrame(const cv::Mat& frame, uint64_t timestamp_us) {
    std::lock_guard<std::mutex> audioLock(streamMtx);
    if (start_time_us == 0) {
        start_time_us = timestamp_us;
    }
    const int in_linesize[1] = { 3 * width };
    sws_scale(sws_ctx, (const uint8_t* const*)&frame.data, in_linesize, 0, height, yuv_frame->data, yuv_frame->linesize);
    
    int64_t elapsed_us = timestamp_us - start_time_us;
    int64_t pts = av_rescale_q(elapsed_us, {1, 1000000}, video_ctx->time_base);
    if (last_video_pts != -1 && pts <= last_video_pts) {
        pts = last_video_pts + 1;
    }
    yuv_frame->pts = pts;
    last_video_pts = pts;

    avcodec_send_frame(video_ctx, yuv_frame);
    while (avcodec_receive_packet(video_ctx, packet) == 0) {
        av_packet_rescale_ts(packet, video_ctx->time_base, video_stream->time_base);
        packet->stream_index = video_stream->index;
        
        if (packet->dts != AV_NOPTS_VALUE) {
            if (last_video_dts != -1 && packet->dts <= last_video_dts) {
                packet->dts = last_video_dts + 1;
            }
            last_video_dts = packet->dts;
        }
        if (packet->pts != AV_NOPTS_VALUE && packet->dts != AV_NOPTS_VALUE && packet->pts < packet->dts) {
            packet->pts = packet->dts;
        }

        av_interleaved_write_frame(output_context, packet);
        av_packet_unref(packet);
    }
    return true;
}

bool RTSPStreamer::sendAudio(const std::vector<float>& audio_data, uint64_t timestamp_us) {
    std::lock_guard<std::mutex> audioLock(streamMtx);
    if (start_time_us == 0) {
        start_time_us = timestamp_us;
    }

    if (audio_data.size() < (size_t)audio_frame->nb_samples) return false;
    
    memcpy(audio_frame->data[0], audio_data.data(), audio_frame->nb_samples * sizeof(float));
    
    int64_t elapsed_us = timestamp_us - start_time_us;
    int64_t pts = av_rescale_q(elapsed_us, {1, 1000000}, audio_ctx->time_base);
    if (last_audio_pts != -1 && pts <= last_audio_pts) {
        pts = last_audio_pts + 1;
    }
    audio_frame->pts = pts;
    last_audio_pts = pts;

    avcodec_send_frame(audio_ctx, audio_frame);
    while (avcodec_receive_packet(audio_ctx, packet) == 0) {
        av_packet_rescale_ts(packet, audio_ctx->time_base, audio_stream->time_base);
        packet->stream_index = audio_stream->index;

        if (packet->dts != AV_NOPTS_VALUE) {
            if (last_audio_dts != -1 && packet->dts <= last_audio_dts) {
                packet->dts = last_audio_dts + 1;
            }
            last_audio_dts = packet->dts;
        }
        if (packet->pts != AV_NOPTS_VALUE && packet->dts != AV_NOPTS_VALUE && packet->pts < packet->dts) {
            packet->pts = packet->dts;
        }

        av_interleaved_write_frame(output_context, packet);
        av_packet_unref(packet);
    }
    return true;
}

RTSPStreamer::~RTSPStreamer() {
    av_write_trailer(output_context);
    av_frame_free(&yuv_frame); av_frame_free(&audio_frame);
    av_packet_free(&packet); sws_freeContext(sws_ctx);
    avcodec_free_context(&video_ctx); avcodec_free_context(&audio_ctx);
    avformat_free_context(output_context);
}