#include "devconsole/log_capture.h"

#include <unistd.h>

#include <cerrno>

namespace devconsole {

namespace {

void writeAll(const char* data, size_t size) {
    while (size > 0) {
        const ssize_t n = ::write(2, data, size);
        if (n < 0) {
            if (errno == EINTR) continue;
            return;
        }
        data += n;
        size -= size_t(n);
    }
}

}  // namespace

LogCapture::LogCapture() {
    std::fflush(stderr);
    stream_ = funopen(this, nullptr, &LogCapture::write, nullptr, nullptr);
    if (!stream_) return;
    std::setvbuf(stream_, nullptr, _IONBF, 0);  // unbuffered, like stderr
    original_ = stderr;
    stderr = stream_;  // libc's __stderrp, which every stdio write to stderr in the process reads
}

LogCapture::~LogCapture() {
    if (!stream_) return;
    stderr = original_;
    std::fclose(stream_);
}

int LogCapture::write(void* cookie, const char* data, int size) {
    writeAll(data, size_t(size));
    auto* self = static_cast<LogCapture*>(cookie);
    std::lock_guard<std::mutex> lock(self->mutex_);
    for (int i = 0; i < size; i++) {
        if (data[i] == '\n') {
            self->lines_.push_back(std::move(self->partial_));
            self->partial_.clear();
        } else if (data[i] != '\r') {
            self->partial_ += data[i];
        }
    }
    return size;
}

std::vector<std::string> LogCapture::take() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> out;
    out.swap(lines_);
    return out;
}

void LogCapture::writeThrough(const std::string& line) {
    writeAll(line.data(), line.size());
    writeAll("\n", 1);
}

}  // namespace devconsole
