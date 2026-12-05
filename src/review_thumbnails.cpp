#include "review_thumbnails.h"
#include "media_av.h"
#include "review_geometry.h"
#include <condition_variable>
#include <mutex>
#include <thread>

extern "C" {
#include <libswscale/swscale.h>
}

namespace cc {
namespace {
class ThumbnailDecoder {
    const std::atomic_bool& stopping;
    av::Input input;
    AVStream* stream{};
    std::unique_ptr<AVCodecContext, av::Delete<AVCodecContext, avcodec_free_context>> codec;
    av::Packet packet{av::packet()};
    av::Frame before{av::frame()}, after{av::frame()};
    SwsContext* scaler{};
    int64_t origin{}, beforePts{AV_NOPTS_VALUE}, afterPts{AV_NOPTS_VALUE};
    bool draining{};

    int64_t ticks(double seconds) const {
        return av_rescale_q_rnd(int64_t(std::llround(seconds * AV_TIME_BASE)), AV_TIME_BASE_Q,
                                stream->time_base, AV_ROUND_DOWN);
    }
    bool read(AVFrame* frame) {
        av_frame_unref(frame);
        for (;;) {
            av::check_cancel(stopping);
            auto result = avcodec_receive_frame(codec.get(), frame);
            if (result >= 0)
                return true;
            if (result == AVERROR_EOF)
                return false;
            if (result != AVERROR(EAGAIN))
                av::check(result, "Cannot decode a review frame");
            if (draining)
                return false;
            do {
                av_packet_unref(packet.get());
                result = av_read_frame(input.get(), packet.get());
                if (result == AVERROR_EOF) {
                    draining = true;
                    break;
                }
                av::check(result, "Cannot read the review video");
                av::check_cancel(stopping);
            } while (packet->stream_index != stream->index);
            av::check(avcodec_send_packet(codec.get(), draining ? nullptr : packet.get()),
                      "Cannot submit a review frame");
        }
    }
    void read_next() {
        afterPts = AV_NOPTS_VALUE;
        while (read(after.get())) {
            afterPts = after->best_effort_timestamp;
            if (afterPts != AV_NOPTS_VALUE)
                break;
        }
    }

  public:
    ThumbnailDecoder(const fs::path& source, const std::atomic_bool& stop)
        : stopping(stop), input(av::open(source, &stop)) {
        const AVCodec* decoder{};
        int index = av_find_best_stream(input.get(), AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
        av::check(index, "Cannot find the review video stream");
        stream = input->streams[index];
        origin = input->start_time == AV_NOPTS_VALUE ? 0 : ticks(av::start_time(*input));
        codec.reset(avcodec_alloc_context3(decoder));
        if (!codec)
            throw std::bad_alloc();
        av::check(avcodec_parameters_to_context(codec.get(), stream->codecpar),
                  "Cannot configure review decoding");
        codec->thread_count = 2;
        codec->thread_type = FF_THREAD_SLICE;
        av::check(avcodec_open2(codec.get(), decoder, nullptr), "Cannot start review decoding");
    }
    ~ThumbnailDecoder() {
        sws_freeContext(scaler);
    }
    bool covers(double time) const {
        auto pts = origin + ticks(time);
        return beforePts != AV_NOPTS_VALUE && pts >= beforePts &&
               (afterPts == AV_NOPTS_VALUE || pts < afterPts);
    }
    ReviewThumbnailPtr sample(double time, int width, int height) {
        // Seek only when the next target falls outside the nearby decoded frames.
        auto target = origin + ticks(time);
        auto first = stream->start_time == AV_NOPTS_VALUE ? origin : stream->start_time;
        if (beforePts == AV_NOPTS_VALUE || target < beforePts ||
            (afterPts != AV_NOPTS_VALUE && target > afterPts + ticks(0.35))) {
            auto seek = std::max(target, first);
            if (stream->duration > 0)
                seek = std::min(seek, first + stream->duration - 1);
            if (av_seek_frame(input.get(), stream->index, seek, AVSEEK_FLAG_BACKWARD) < 0)
                av::check(av_seek_frame(input.get(), stream->index, first, AVSEEK_FLAG_BACKWARD),
                          "Cannot seek the review video");
            avcodec_flush_buffers(codec.get());
            draining = false;
            beforePts = AV_NOPTS_VALUE;
            read_next();
        }
        while (afterPts != AV_NOPTS_VALUE && (afterPts <= target || beforePts == AV_NOPTS_VALUE)) {
            std::swap(before, after);
            beforePts = afterPts;
            read_next();
        }
        if (beforePts == AV_NOPTS_VALUE)
            return {};
        auto aspect = av_guess_sample_aspect_ratio(input.get(), stream, before.get());
        int displayWidth = aspect.num > 0 && aspect.den > 0
                               ? std::max(1, int(av_rescale(before->width, aspect.num, aspect.den)))
                               : before->width;
        auto size = centered_video({0, 0, width, height}, displayWidth, before->height);
        auto image = std::make_shared<ReviewThumbnail>();
        image->width = size.width();
        image->height = size.height();
        auto pixelsCount = size_t(image->width) * image->height;
        // Give swscale room for its vectorized writes at the end of the bitmap.
        image->pixels.resize(pixelsCount + 16 / sizeof(uint32_t));
        scaler = sws_getCachedContext(scaler, before->width, before->height, AVPixelFormat(before->format),
                                      image->width, image->height, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr,
                                      nullptr, nullptr);
        if (!scaler)
            throw Error("Cannot scale the review frame");
        int colorspace = before->colorspace == AVCOL_SPC_UNSPECIFIED ? SWS_CS_DEFAULT : before->colorspace;
        auto* coefficients = sws_getCoefficients(colorspace);
        sws_setColorspaceDetails(scaler, coefficients, before->color_range == AVCOL_RANGE_JPEG, coefficients,
                                 1, 0, 1 << 16, 1 << 16);
        uint8_t* pixels[4]{reinterpret_cast<uint8_t*>(image->pixels.data())};
        int strides[4]{image->width * 4};
        av::check(sws_scale(scaler, before->data, before->linesize, 0, before->height, pixels, strides),
                  "Cannot render the review frame");
        image->pixels.resize(pixelsCount);
        return image;
    }
};
} // namespace

struct ReviewThumbnails::Worker {
    HWND window;
    double duration;
    std::mutex mutex;
    std::condition_variable wake;
    std::atomic_bool stopping{};
    std::vector<ReviewThumbnailPtr> tiles;
    ReviewThumbnailPtr hover;
    std::optional<double> requested;
    unsigned stripVersion{}, previewVersion{}, hoverSession{};
    size_t nextTile{};
    std::thread thread;

    Worker(HWND target, fs::path source, double length)
        : window(target), duration(length), thread([this, source = std::move(source)] { run(source); }) {}
    ~Worker() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        wake.notify_one();
        thread.join();
    }
    void run(const fs::path& source) {
        try {
            ThumbnailDecoder decoder(source, stopping);
            std::optional<ThumbnailDecoder> previewDecoder;
            ReviewThumbnailPtr lastPreview;
            unsigned decodedPreview{};
            std::unique_lock lock(mutex);
            while (!stopping) {
                wake.wait(lock, [&] {
                    return stopping || (requested && previewVersion != decodedPreview) ||
                           nextTile < tiles.size();
                });
                if (stopping)
                    break;
                if (requested && previewVersion != decodedPreview) {
                    auto time = *requested;
                    auto session = hoverSession;
                    decodedPreview = previewVersion;
                    lock.unlock();
                    if (!previewDecoder)
                        previewDecoder.emplace(source, stopping);
                    if (!lastPreview || !previewDecoder->covers(time))
                        lastPreview = previewDecoder->sample(time, 576, 360);
                    lock.lock();
                    // Keep the preview moving even when pointer events arrive faster than decoding.
                    if (requested && session == hoverSession && hover != lastPreview) {
                        hover = lastPreview;
                        PostMessageW(window, review_thumbnails_msg, 0, 0);
                    }
                } else {
                    auto slot = nextTile++;
                    auto version = stripVersion;
                    auto time = duration * (slot + 0.5) / tiles.size();
                    lock.unlock();
                    auto tile = decoder.sample(time, 192, 120);
                    lock.lock();
                    if (version == stripVersion && tile) {
                        tiles[slot] = std::move(tile);
                        PostMessageW(window, review_thumbnails_msg, 0, 0);
                    }
                }
            }
        } catch (const std::exception&) {
            // Filmstrip decoding is optional. The review player owns its own decoder.
        }
    }
};

ReviewThumbnails::ReviewThumbnails(HWND window, fs::path source, double duration)
    : worker(std::make_unique<Worker>(window, std::move(source), duration)) {}
ReviewThumbnails::~ReviewThumbnails() = default;

void ReviewThumbnails::set_strip_size(int count) {
    std::lock_guard lock(worker->mutex);
    if (worker->tiles.size() == size_t(count))
        return;
    worker->tiles.assign(count, {});
    worker->nextTile = 0;
    ++worker->stripVersion;
    worker->wake.notify_one();
}
void ReviewThumbnails::request_preview(std::optional<double> time) {
    std::lock_guard lock(worker->mutex);
    if (worker->requested == time)
        return;
    worker->requested = time;
    if (!time) {
        ++worker->hoverSession;
        worker->hover.reset();
    }
    ++worker->previewVersion;
    worker->wake.notify_one();
}
std::vector<ReviewThumbnailPtr> ReviewThumbnails::strip() const {
    std::lock_guard lock(worker->mutex);
    return worker->tiles;
}
ReviewThumbnailPtr ReviewThumbnails::preview() const {
    std::lock_guard lock(worker->mutex);
    return worker->hover;
}
} // namespace cc
