#include <huxerui/android/platform_registry.h>

#include "../../../../../src/live_activities_platform.h"

namespace huxerui::liveactivities::detail {
namespace {

constexpr char module_name[] = "liveactivities/presentation";

struct AndroidBridge {
  PlatformChannel channel;
};

} // namespace

Task<std::string> InvokePlatform(std::string method, PlatformPayload payload) {
  auto bridge = UseService<AndroidBridge>();
  if (!bridge->channel.IsOpen()) {
    try {
      bridge->channel = OpenPlatformModule<PlatformChannel>(module_name);
    } catch (const std::runtime_error&) {
      co_return "unavailable";
    }
  }
  co_return co_await AwaitCallback<std::string>(
      [channel = bridge->channel, method = std::move(method), payload = std::move(payload)](auto done) {
        const auto request = channel.Invoke<std::string>(method, payload, [done](PlatformResult<std::string> result) {
          if (const auto* status = std::get_if<std::string>(&result)) {
            done.Complete(*status);
          } else {
            done.Complete("failed");
          }
        });
        return [channel, request] { channel.Cancel(request); };
      });
}

void RegisterAndroid(ApplicationContext& context) {
  context.Provide(std::make_shared<AndroidBridge>());
  android::JavaPlatformModuleFactory<PlatformChannel> factory;
  factory.class_name = "org.huxerui.lib.liveactivities.LiveActivitiesModule$Factory";
  factory.create = [](PlatformChannel channel) { return channel; };
  context.RegisterPlatformModule<PlatformChannel>(module_name, std::move(factory));
}

} // namespace liveactivities::detail
