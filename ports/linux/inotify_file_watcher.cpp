#include "inotify_file_watcher.h"

#include <sys/inotify.h>
#include <unistd.h>

#include "path_map.h"

namespace phone::linux_port {

InotifyFileWatcher::InotifyFileWatcher(std::filesystem::path root)
    : root_(std::move(root)), fd_(inotify_init1(IN_NONBLOCK | IN_CLOEXEC)) {}

InotifyFileWatcher::~InotifyFileWatcher() {
  stop();
  if (fd_ >= 0) close(fd_);
}

bool InotifyFileWatcher::watch(const std::string& directory, Callback callback) {
  stop();
  if (fd_ < 0) return false;
  const auto real = resolveUnderRoot(root_, directory);
  if (!real) return false;
  const int wd = inotify_add_watch(fd_, real->c_str(),
                                   IN_CREATE | IN_CLOSE_WRITE | IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE | IN_ONLYDIR);
  if (wd < 0) return false;  // for example the directory does not exist yet
  watchDescriptor_ = wd;
  directory_ = directory;
  callback_ = std::move(callback);
  return true;
}

void InotifyFileWatcher::stop() {
  if (fd_ >= 0 && watchDescriptor_ >= 0) inotify_rm_watch(fd_, watchDescriptor_);
  watchDescriptor_ = -1;
  callback_ = nullptr;
}

void InotifyFileWatcher::dispatch() {
  if (fd_ < 0) return;
  alignas(inotify_event) char buffer[4096];
  for (;;) {
    const ssize_t n = read(fd_, buffer, sizeof buffer);
    if (n <= 0) return;  // nothing more (EAGAIN) or an error
    for (char* p = buffer; p < buffer + n;) {
      const auto* ev = reinterpret_cast<const inotify_event*>(p);
      p += sizeof(inotify_event) + ev->len;
      if (!callback_ || ev->wd != watchDescriptor_) continue;

      if (ev->mask & IN_Q_OVERFLOW) {
        // Events were lost: report the directory itself so the owner reloads everything.
        callback_(hal::FileEvent{hal::FileEventType::Modified, directory_});
        continue;
      }
      if ((ev->mask & IN_ISDIR) || ev->len == 0) continue;

      hal::FileEventType type = hal::FileEventType::Modified;
      if (ev->mask & (IN_CREATE | IN_MOVED_TO)) type = hal::FileEventType::Created;
      if (ev->mask & (IN_DELETE | IN_MOVED_FROM)) type = hal::FileEventType::Deleted;
      const std::string prefix = directory_ == "/" ? "/" : directory_ + "/";
      callback_(hal::FileEvent{type, prefix + ev->name});
    }
  }
}

}  // namespace phone::linux_port
