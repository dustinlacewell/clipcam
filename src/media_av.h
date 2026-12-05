#pragma once

#include "child_process.h"
#include <atomic>
#include <functional>
#include <memory>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/buffersink.h>
#include <libavformat/avformat.h>
}

namespace cc::av {
template <class T, void (*Free)(T**)> struct Delete {
    void operator()(T* p) const { Free(&p); }
};
using Frame = std::unique_ptr<AVFrame, Delete<AVFrame, av_frame_free>>;
using Packet = std::unique_ptr<AVPacket, Delete<AVPacket, av_packet_free>>;
using Input = std::unique_ptr<AVFormatContext, Delete<AVFormatContext, avformat_close_input>>;

struct Option {
    const char* key;
    std::string value;
};
class Options {
  public:
    AVDictionary* value{};
    Options() = default;
    Options(const Options&) = delete;
    ~Options() { av_dict_free(&value); }
    void set(const char*, const std::string&);
};

void check(int result, const char* operation);
void check_cancel(const std::atomic_bool&);
std::string utf8(const fs::path&);
Frame frame();
Packet packet();
bool read(AVFilterContext*, AVFrame*, const std::atomic_bool* cancel = nullptr,
          const std::atomic_bool* stop = nullptr);
Input open(const fs::path&, const std::atomic_bool* cancel = nullptr);
int stream_index(const AVFormatContext&, AVMediaType);
double start_time(const AVFormatContext&);

class Graph {
    std::unique_ptr<AVFilterGraph, Delete<AVFilterGraph, avfilter_graph_free>> graph{avfilter_graph_alloc()};

  public:
    Graph();
    AVFilterContext* filter(const char*, const std::string& args = {});
    AVFilterContext* movie(const fs::path&, bool audio, double seek = 0, const char* format = nullptr,
                           const std::string& formatOptions = {});
    AVFilterContext* chain(AVFilterContext*, bool audio, const std::string& filters);
    void ready();
};

class Output {
    AVFormatContext* format{};
    std::string filename;

  public:
    explicit Output(const fs::path&);
    Output(const Output&) = delete;
    ~Output();
    AVStream* stream();
    AVStream* copy(const AVStream&);
    void start();
    void write(AVPacket*, AVRational, const AVStream&);
    void finish();
};

struct Codec {
    const char* name;
    int64_t bitrate{};
    std::vector<Option> options;
    int flags{};
    std::string stats;
};
class Encoder {
    Codec codec;
    std::unique_ptr<AVCodecContext, Delete<AVCodecContext, avcodec_free_context>> context;
    Packet encoded{packet()};
    Output* output;
    AVStream* stream{};
    void send(AVFrame*);

  public:
    Encoder(AVFilterContext*, Codec, Output*);
    void push(AVFrame* value) { send(value); }
    void finish() { send(nullptr); }
    std::string stats() const;
};

using Progress = std::function<void(double)>;
std::string encode(AVFilterContext* video, Codec videoCodec, AVFilterContext* audio, Codec audioCodec,
                   const fs::path& destination, const std::atomic_bool& cancel,
                   const std::atomic_bool* stop = nullptr, const Progress& progress = {});
} // namespace cc::av
