#import <Foundation/Foundation.h>

#include "../../../src/live_activities_platform.h"

extern "C" void HUXLiveActivitiesSubmit(const void* request, void (^completion)(NSString*));

namespace huxerui::liveactivities::detail {
namespace {

NSString* String(std::string_view value) {
  return [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSUTF8StringEncoding];
}

NSDictionary* Request(std::string_view method, const PlatformPayload& payload) {
  NSMutableDictionary* request = [NSMutableDictionary dictionaryWithObject:String(method) forKey:@"method"];
  for (const auto& [key, value] : payload.AsObject()) {
    if (value.Kind() == PlatformPayloadKind::String) {
      request[String(key)] = String(value.AsString());
    } else if (value.Kind() == PlatformPayloadKind::Integer) {
      request[String(key)] = @(value.AsInteger());
    }
  }
  return request;
}

} // namespace

Task<std::string> InvokePlatform(std::string method, PlatformPayload payload) {
  co_return co_await AwaitCallback<std::string>(
      [method = std::move(method), payload = std::move(payload)](auto done) {
        NSDictionary* request = Request(method, payload);
        HUXLiveActivitiesSubmit((__bridge const void*)request, ^(NSString* result) {
          done.Complete(std::string(result.UTF8String));
        });
        return std::function<void()>{};
      });
}

} // namespace liveactivities::detail
