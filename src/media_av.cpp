#include "media_av.h"
#include <algorithm>
#include <mutex>

extern "C" {
#include <libavdevice/avdevice.h>
#include <libavutil/opt.h>
}

namespace cc::av {
void check(int result, const char* operation) {
    if (result >= 0)
        return;
    char detail[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(result, detail, sizeof(detail));
    throw Error(std::string(operation) + ": " + detail);
}
void check_cancel(const std::atomic_bool& cancel) {
    if (cancel.load())
        throw Error("Video processing canceled.");
}
std::string utf8(const fs::path& path) {
    const auto value = path.u8string();
    return {reinterpret_cast<const char*>(value.data()), value.size()};
}
Frame frame() {
    Frame result(av_frame_alloc());
    if (!result)
        throw std::bad_alloc();
    return result;
}
Packet packet() {
    Packet result(av_packet_alloc());
    if (!result)
        throw std::bad_alloc();
    return result;
}
void Options::set(const char* key, const std::string& setting) {
    check(av_dict_set(&value, key, setting.c_str(), 0), "Cannot set a video option");
}
bool read(AVFilterContext* sink, AVFrame* value, const std::atomic_bool* cancel, const std::atomic_bool* stop) {
    av_frame_unref(value);
    for (;;) {
        if (cancel)
            check_cancel(*cancel);
        if (stop && stop->load())
            return false;
        auto result = av_buffersink_get_frame(sink, value);
        if (result == AVERROR(EAGAIN) && stop) {
            Sleep(1);
            continue;
        }
        if (result == AVERROR_EOF)
            return false;
        check(result, "Cannot read the next frame");
        return true;
    }
}
Input open(const fs::path& path, const std::atomic_bool* cancel) {
    auto* format = avformat_alloc_context();
    if (!format)
        throw std::bad_alloc();
    if (cancel) {
        format->interrupt_callback = {[](void* flag) -> int {
            return static_cast<const std::atomic_bool*>(flag)->load();
        }, const_cast<std::atomic_bool*>(cancel)};
    }
    const auto url = utf8(path);
    check(avformat_open_input(&format, url.c_str(), nullptr, nullptr), "Cannot open the recording");
    Input input(format);
    check(avformat_find_stream_info(input.get(), nullptr), "Cannot read the recording streams");
    return input;
}
int stream_index(const AVFormatContext& format, AVMediaType type) {
    for (unsigned i = 0; i < format.nb_streams; ++i)
        if (format.streams[i]->codecpar->codec_type == type)
            return int(i);
    return -1;
}
double start_time(const AVFormatContext& input) {
    return input.start_time == AV_NOPTS_VALUE ? 0.0 : input.start_time / double(AV_TIME_BASE);
}

Graph::Graph() {
    if (!graph)
        throw std::bad_alloc();
    static std::once_flag registered;
    std::call_once(registered, avdevice_register_all);
}
AVFilterContext* Graph::filter(const char* kind, const std::string& args) {
    const auto* definition = avfilter_get_by_name(kind);
    if (!definition)
        throw Error(std::string("Missing video filter: ") + kind);
    AVFilterContext* node{};
    const auto name = std::to_string(graph->nb_filters);
    check(avfilter_graph_create_filter(&node, definition, name.c_str(), args.c_str(), nullptr, graph.get()),
          "Cannot create a media filter");
    return node;
}
AVFilterContext* Graph::movie(const fs::path& path, bool audio, double seek, const char* format,
                              const std::string& formatOptions) {
    const auto name = std::to_string(graph->nb_filters);
    auto* node = avfilter_graph_alloc_filter(graph.get(), avfilter_get_by_name(audio ? "amovie" : "movie"),
                                            name.c_str());
    if (!node)
        throw Error("Cannot create a media input filter.");
    Options options;
    options.set("filename", utf8(path));
    options.set("seek_point", std::to_string(seek));
    if (format)
        options.set("format_name", format);
    if (!formatOptions.empty())
        options.set("format_opts", formatOptions);
    check(avfilter_init_dict(node, &options.value), "Cannot open a media input");
    return node;
}
AVFilterContext* Graph::chain(AVFilterContext* source, bool audio, const std::string& filters) {
    auto* sink = filter(audio ? "abuffersink" : "buffersink");
    if (filters.empty()) {
        check(avfilter_link(source, 0, sink, 0), "Cannot connect the media filters");
        return sink;
    }
    AVFilterInOut* inputs = avfilter_inout_alloc();
    AVFilterInOut* outputs = avfilter_inout_alloc();
    if (!inputs || !outputs) {
        avfilter_inout_free(&inputs);
        avfilter_inout_free(&outputs);
        throw std::bad_alloc();
    }
    inputs->name = av_strdup("out");
    inputs->filter_ctx = sink;
    outputs->name = av_strdup("in");
    outputs->filter_ctx = source;
    const auto result = avfilter_graph_parse_ptr(graph.get(), filters.c_str(), &inputs, &outputs, nullptr);
    avfilter_inout_free(&inputs);
    avfilter_inout_free(&outputs);
    check(result, "Cannot connect the media filters");
    return sink;
}
void Graph::ready() {
    check(avfilter_graph_config(graph.get(), nullptr), "Cannot configure the media filters");
}

Output::Output(const fs::path& path) : filename(utf8(path)) {
    check(avformat_alloc_output_context2(&format, nullptr, nullptr, filename.c_str()),
          "Cannot create the recording file");
}
Output::~Output() {
    if (format) {
        avio_closep(&format->pb);
        avformat_free_context(format);
    }
}
AVStream* Output::stream() {
    auto* result = avformat_new_stream(format, nullptr);
    if (!result)
        throw std::bad_alloc();
    return result;
}
AVStream* Output::copy(const AVStream& from) {
    auto* result = stream();
    check(avcodec_parameters_copy(result->codecpar, from.codecpar), "Cannot copy the video format");
    result->codecpar->codec_tag = 0;
    result->time_base = from.time_base;
    result->avg_frame_rate = from.avg_frame_rate;
    result->sample_aspect_ratio = from.sample_aspect_ratio;
    return result;
}
void Output::start() {
    check(avio_open(&format->pb, filename.c_str(), AVIO_FLAG_WRITE), "Cannot write the recording file");
    Options options;
    const std::string_view kind = format->oformat->name;
    if (kind == "mp4")
        options.set("movflags", "+faststart");
    if (kind == "matroska")
        options.set("flush_packets", "1");
    check(avformat_write_header(format, &options.value), "Cannot start the recording file");
}
void Output::write(AVPacket* value, AVRational base, const AVStream& destination) {
    av_packet_rescale_ts(value, base, destination.time_base);
    value->stream_index = destination.index;
    value->pos = -1;
    check(av_interleaved_write_frame(format, value), "Cannot write a media packet");
}
void Output::finish() {
    check(av_write_trailer(format), "Cannot finish the recording file");
    check(avio_closep(&format->pb), "Cannot close the recording file");
}

Encoder::Encoder(AVFilterContext* sink, Codec settings, Output* destination)
    : codec(std::move(settings)), output(destination) {
    const auto* definition = avcodec_find_encoder_by_name(codec.name);
    if (!definition)
        throw Error(std::string("Missing media encoder: ") + codec.name);
    context.reset(avcodec_alloc_context3(definition));
    if (!context)
        throw std::bad_alloc();
    auto* ctx = context.get();
    ctx->bit_rate = codec.bitrate;
    ctx->flags |= codec.flags | (output ? AV_CODEC_FLAG_GLOBAL_HEADER : 0);
    ctx->time_base = av_buffersink_get_time_base(sink);
    ctx->stats_in = codec.stats.empty() ? nullptr : codec.stats.data();
    if (definition->type == AVMEDIA_TYPE_VIDEO) {
        ctx->width = av_buffersink_get_w(sink);
        ctx->height = av_buffersink_get_h(sink);
        ctx->pix_fmt = AVPixelFormat(av_buffersink_get_format(sink));
        ctx->sample_aspect_ratio = av_buffersink_get_sample_aspect_ratio(sink);
        ctx->colorspace = av_buffersink_get_colorspace(sink);
        ctx->color_range = av_buffersink_get_color_range(sink);
        ctx->framerate = av_buffersink_get_frame_rate(sink);
        if (!ctx->framerate.num)
            ctx->framerate = {30, 1};
        if (auto* hardware = av_buffersink_get_hw_frames_ctx(sink)) {
            ctx->hw_frames_ctx = av_buffer_ref(hardware);
            if (!ctx->hw_frames_ctx)
                throw std::bad_alloc();
        }
    } else {
        ctx->sample_rate = av_buffersink_get_sample_rate(sink);
        ctx->sample_fmt = AVSampleFormat(av_buffersink_get_format(sink));
        check(av_buffersink_get_ch_layout(sink, &ctx->ch_layout), "Cannot read the audio layout");
    }
    Options options;
    for (const auto& option : codec.options)
        options.set(option.key, option.value);
    check(avcodec_open2(ctx, definition, &options.value), "Cannot start the media encoder");
    if (const auto* unknown = av_dict_get(options.value, "", nullptr, AV_DICT_IGNORE_SUFFIX))
        throw Error(std::string("Unknown encoder option: ") + unknown->key);
    if (ctx->frame_size > 0 && definition->type == AVMEDIA_TYPE_AUDIO)
        av_buffersink_set_frame_size(sink, unsigned(ctx->frame_size));
    if (output) {
        stream = output->stream();
        stream->time_base = ctx->time_base;
        stream->avg_frame_rate = ctx->framerate;
        check(avcodec_parameters_from_context(stream->codecpar, ctx), "Cannot set the media format");
    }
}
void Encoder::send(AVFrame* value) {
    if (value && context->codec_type == AVMEDIA_TYPE_VIDEO)
        value->pict_type = AV_PICTURE_TYPE_NONE;
    check(avcodec_send_frame(context.get(), value), "Cannot send a frame to the encoder");
    for (;;) {
        av_packet_unref(encoded.get());
        auto result = avcodec_receive_packet(context.get(), encoded.get());
        if (result == AVERROR(EAGAIN) || result == AVERROR_EOF)
            return;
        check(result, "Cannot encode a media frame");
        if (output)
            output->write(encoded.get(), context->time_base, *stream);
    }
}
std::string Encoder::stats() const {
    return context->stats_out ? context->stats_out : "";
}
std::string encode(AVFilterContext* video, Codec videoCodec, AVFilterContext* audio, Codec audioCodec,
                   const fs::path& destination, const std::atomic_bool& cancel, const std::atomic_bool* stop,
                   const Progress& progress) {
    check_cancel(cancel);
    auto output = destination.empty() ? nullptr : std::make_unique<Output>(destination);
    Encoder picture(video, std::move(videoCodec), output.get());
    auto sound = audio ? std::make_unique<Encoder>(audio, std::move(audioCodec), output.get()) : nullptr;
    if (output)
        output->start();
    auto v = frame(), a = frame();
    auto vbase = av_buffersink_get_time_base(video);
    auto abase = audio ? av_buffersink_get_time_base(audio) : AVRational{1, 1};
    bool haveVideo = read(video, v.get(), &cancel, stop);
    bool haveAudio = audio && read(audio, a.get());
    bool sentVideo = false;
    while ((haveVideo || haveAudio) && !(stop && stop->load())) {
        check_cancel(cancel);
        if (haveVideo && (!haveAudio || av_compare_ts(v->pts, vbase, a->pts, abase) <= 0)) {
            picture.push(v.get());
            sentVideo = true;
            if (progress)
                progress(v->pts * av_q2d(vbase));
            haveVideo = read(video, v.get(), &cancel, stop);
        } else {
            sound->push(a.get());
            haveAudio = read(audio, a.get());
        }
    }
    check_cancel(cancel);
    if (!sentVideo)
        throw Error("The recording has no video frames.");
    picture.finish();
    if (sound)
        sound->finish();
    if (output)
        output->finish();
    return picture.stats();
}
} // namespace cc::av
