#include "live_activities_platform.h"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace huxerui::liveactivities {
namespace {

SubmissionResult DecodeResult(std::string_view result) {
  if (result == "live") return {Status::Accepted, PresentationRequest::LiveActivity};
  if (result == "notification") return {Status::Accepted, PresentationRequest::Notification};
  if (result == "accepted") return {Status::Accepted, {}};
  if (result == "already-active") return {Status::AlreadyActive, {}};
  if (result == "not-found") return {Status::NotFound, {}};
  if (result == "unauthorized") return {Status::Unauthorized, {}};
  if (result == "unavailable") return {Status::Unavailable, {}};
  if (result == "foreground-required") return {Status::ForegroundRequired, {}};
  if (result == "invalid-argument") return {Status::InvalidArgument, {}};
  return {Status::Failed, {}};
}

PlatformPayload Timestamp(std::optional<std::chrono::system_clock::time_point> time) {
  if (!time) return {};
  return std::chrono::duration_cast<std::chrono::milliseconds>(time->time_since_epoch()).count();
}

bool ContainsNull(std::string_view value) {
  return value.find('\0') != std::string_view::npos;
}

Task<SubmissionResult> Submit(std::string method, std::string identifier, std::optional<Uri> route,
                              std::optional<ActivityContent> content) {
  if (identifier.empty() || ContainsNull(identifier)) co_return SubmissionResult{Status::InvalidArgument, {}};

  PlatformPayload arguments;
  try {
    PlatformPayload::Object fields{{"id", std::move(identifier)}};
    if (route) {
      auto scheme = route->Scheme();
      std::string normalized(scheme);
      for (auto& letter : normalized) {
        if (letter >= 'A' && letter <= 'Z') letter = static_cast<char>(letter + ('a' - 'A'));
      }
      if (normalized == "file" || normalized == "content") {
        co_return SubmissionResult{Status::InvalidArgument, {}};
      }
      fields.emplace("url", route->ToString());
    }
    if (content) {
      auto resources = UseService<Resources>();
      auto title = resources->GetString(content->title);
      auto stage = resources->GetString(content->stage);
      if (title.empty() || ContainsNull(title) || ContainsNull(stage) ||
          (content->progress_percent && *content->progress_percent > 100) ||
          (content->stale_at && *content->stale_at <= std::chrono::system_clock::now())) {
        co_return SubmissionResult{Status::InvalidArgument, {}};
      }
      fields.emplace("title", std::move(title));
      fields.emplace("stage", std::move(stage));
      fields.emplace("progress", content->progress_percent ? PlatformPayload(*content->progress_percent)
                                                           : PlatformPayload{});
      fields.emplace("eta", Timestamp(content->estimated_completion));
      fields.emplace("stale", Timestamp(content->stale_at));
    }
    arguments = PlatformPayload(std::move(fields));
  } catch (const std::invalid_argument&) {
    co_return SubmissionResult{Status::InvalidArgument, {}};
  } catch (const std::length_error&) {
    co_return SubmissionResult{Status::InvalidArgument, {}};
  }
  co_return DecodeResult(co_await detail::InvokePlatform(std::move(method), std::move(arguments)));
}

} // namespace

#if !defined(__ANDROID__) && (!defined(__APPLE__) || !TARGET_OS_IOS || TARGET_OS_MACCATALYST)
Task<std::string> detail::InvokePlatform(std::string, PlatformPayload) {
  co_return "unavailable";
}
#endif

Task<SubmissionResult> StartAsync(ActivityRequest request) {
  return Submit("start", std::move(request.identifier), std::move(request.activation_url), std::move(request.content));
}

Task<SubmissionResult> UpdateAsync(std::string identifier, ActivityContent content) {
  return Submit("update", std::move(identifier), {}, std::move(content));
}

Task<Status> EndAsync(std::string identifier) {
  co_return (co_await Submit("end", std::move(identifier), {}, {})).status;
}

void Install(ApplicationContext& context) {
#if defined(__ANDROID__)
  detail::RegisterAndroid(context);
#else
  (void)context;
#endif
}

} // namespace liveactivities
