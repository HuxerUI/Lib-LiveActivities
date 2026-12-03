#pragma once

#include <chrono>
#include <optional>
#include <string>

#include <huxerui/app.h>
#include <huxerui/data.h>
#include <huxerui/resource.h>
#include <huxerui/task.h>

namespace huxerui::liveactivities {

/// @brief A complete display snapshot for an ongoing application task.
/// Text is resolved against the calling task's HuxerUI resource context on submission. Each update replaces the
/// previous snapshot, including optional fields. Only include information suitable for system surfaces.
struct ActivityContent {
  /// Display title. Must resolve to nonempty UTF-8 text without embedded null characters.
  StringVariant title;
  /// Optional UTF-8 description of the current stage, such as "Courier on the way". An empty string omits the
  /// description. Embedded null characters are invalid.
  StringVariant stage;
  /// Determinate progress in the inclusive range [0, 100]. An empty value omits the progress indicator.
  std::optional<unsigned> progress_percent;
  /// Absolute estimated completion time. An empty value omits the estimate.
  std::optional<std::chrono::system_clock::time_point> estimated_completion;
  /// Absolute time when this snapshot is expected to become outdated. Supply a future time when setting this field.
  /// iOS marks the content stale. Android API 26 and later may automatically remove the notification at this time.
  std::optional<std::chrono::system_clock::time_point> stale_at;
};

/// @brief Describes a new system presentation and the application route that opens its task.
struct ActivityRequest {
  /// Stable, application-owned UTF-8 identifier, without embedded null characters. Persist it if the application
  /// must update or end the activity after relaunch. Use a new identity for each distinct execution of a task.
  std::string identifier;
  /// Absolute app-owned deep link, fixed for the lifetime of this activity. On iOS the application registers its
  /// URL scheme and uses this value as the Widget Extension's tap destination. Route it through UrlActivation and
  /// validate the current user's access to the task before navigation.
  Uri activation_url;
  /// Initial content to display.
  ActivityContent content;
};

/// @brief Reports the outcome that the library can observe when submitting an operation.
enum class Status {
  /// Submission completed without a reported error. For EndAsync, an already absent activity also succeeds.
  Accepted,
  /// The identifier already has a live presentation. StartAsync leaves that presentation and route unchanged.
  AlreadyActive,
  /// The activity to update is known to be absent, ended, or dismissed.
  NotFound,
  /// Application, system, or channel settings currently prevent submitting the presentation.
  Unauthorized,
  /// The platform or required application-shell configuration is unavailable.
  Unavailable,
  /// The platform requires the application to be in the foreground to start the activity.
  ForegroundRequired,
  /// The identifier, route, content, or platform content size is invalid.
  InvalidArgument,
  /// The configured platform operation reported an operational failure.
  Failed,
};

/// @brief Identifies the presentation requested by the library.
enum class PresentationRequest {
  /// ActivityKit on iOS, or a notification submitted with a promotion request on Android.
  LiveActivity,
  /// An Android notification submitted without requesting promotion.
  Notification,
};

/// @brief A submission outcome and, on success, the requested presentation.
/// The system determines whether, where, and when an accepted request actually appears.
struct SubmissionResult {
  Status status = Status::Unavailable;
  std::optional<PresentationRequest> requested_presentation;
};

/// @brief Starts an activity associated with a single ongoing application task.
/// Await from a TaskScope on the application thread after installing the library. Use the application scope for work
/// that outlives a window.
/// The system owns the accepted presentation. Canceling the awaiting task does not withdraw a submitted activity.
/// On iOS the application must be in the foreground. Android falls back to a standard notification when promotion
/// is unavailable and notification settings permit submission.
/// @param request Owned logical identifier, task route, and first display snapshot.
/// @return A Task yielding the submission outcome and requested presentation.
/// @code{.cpp}
/// using namespace huxerui;
/// auto tasks = UseApplicationTaskScope();
/// tasks.Launch([]() -> Task<void> {
///   (void)co_await liveactivities::StartAsync({
///       .identifier = "delivery:D-1042",
///       .activation_url = Uri{"delivery-demo://orders/D-1042"},
///       .content = {.title = "Delivery", .stage = "Preparing your order"},
///   });
/// });
/// @endcode
Task<SubmissionResult> StartAsync(ActivityRequest request);

/// @brief Replaces the display snapshot of an existing activity.
/// Operations for the same identifier are processed in platform submission order. An activity that is known to have
/// ended or been removed is not recreated. The task route remains the one supplied at start.
/// @param identifier Logical identifier supplied to StartAsync.
/// @param content Complete replacement snapshot.
/// @return A Task yielding the submission outcome and requested presentation.
Task<SubmissionResult> UpdateAsync(std::string identifier, ActivityContent content);

/// @brief Ends an activity and asks the system to remove its presentation.
/// Safe to retry. Ending an activity affects only its system presentation. An already absent activity succeeds
/// on configured platforms. This operation can be used during business-state reconciliation after relaunch.
/// @param identifier Logical identifier supplied to StartAsync.
/// @return A Task yielding the withdrawal outcome.
Task<Status> EndAsync(std::string identifier);

/// @brief Installs the application-scoped Live Activities service.
/// Register once in AppOptions::application_hooks. The application owns StartupActivation and its subsequent
/// activation handler. Its platform shell configures notification permissions and any Widget Extension.
/// @param context Application installation context, borrowed for this call only.
void Install(ApplicationContext& context);

} // namespace liveactivities
