#pragma once

#include <huxerui/liveactivities.h>

namespace huxerui::liveactivities::detail {

Task<std::string> InvokePlatform(std::string method, PlatformPayload payload);

#if defined(__ANDROID__)
void RegisterAndroid(ApplicationContext& context);
#endif

} // namespace liveactivities::detail
