#include <huxerui/huxerui.h>
#include <huxerui/liveactivities.h>

#include <array>
#include <chrono>
#include <sstream>

using namespace huxerui;
using namespace std::chrono_literals;
namespace activities = huxerui::liveactivities;

namespace {

using Clock = std::chrono::system_clock;

enum class Stage { Ready, Preparing, OnTheWay, Delivered };
enum class Action { Start, Advance, Finish };

struct Delivery {
  unsigned generation = 0;
  Stage stage = Stage::Ready;
  std::chrono::seconds eta{};

  bool operator==(const Delivery&) const = default;
};

struct Order {
  std::string id;
  std::string title;
  File journal;
  State<Delivery> delivery{Delivery{}};
  State<bool> busy{false};
  State<std::string> status{std::string{}};
};

struct Preview {
  std::array<Order, 2> orders;
  State<std::optional<std::size_t>> selected{std::optional<std::size_t>{}};
  State<std::string> authorization{std::string{}};
};

Delivery LoadDelivery(const File& journal) {
  auto contents = journal.ReadString();
  if (!contents.Succeeded()) return {};
  std::istringstream record(contents.Value());
  unsigned generation = 0;
  int stage = 0;
  std::int64_t eta = 0;
  if (!(record >> generation >> stage >> eta) || generation == 0 ||
      stage < static_cast<int>(Stage::Preparing) || stage > static_cast<int>(Stage::Delivered) ||
      eta < 0 || eta > std::chrono::duration_cast<std::chrono::seconds>(Clock::duration::max()).count()) {
    return {};
  }
  return {generation, static_cast<Stage>(stage), std::chrono::seconds{eta}};
}

Task<bool> SaveDelivery(File journal, Delivery delivery) {
  auto temporary = File(journal.Path() + ".tmp");
  auto line = std::to_string(delivery.generation) + " " + std::to_string(static_cast<int>(delivery.stage)) + " " +
              std::to_string(delivery.eta.count());
  if (!co_await temporary.WriteStringAsync(std::move(line))) co_return false;
  co_return co_await temporary.MoveToAsync(journal, true);
}

std::string Identifier(const Order& order, const Delivery& delivery) {
  return "delivery:" + order.id + ":" + std::to_string(delivery.generation);
}

const char* StageLabel(Stage stage) {
  switch (stage) {
  case Stage::Ready: return "Ready to start";
  case Stage::Preparing: return "Preparing your order";
  case Stage::OnTheWay: return "Courier on the way";
  case Stage::Delivered: return "Delivered";
  }
  return "";
}

const char* StatusLabel(activities::Status status) {
  switch (status) {
  case activities::Status::Accepted: return "Submitted";
  case activities::Status::AlreadyActive: return "Activity already active";
  case activities::Status::NotFound: return "Activity no longer present";
  case activities::Status::Unauthorized: return "Notifications or Live Activities are disabled";
  case activities::Status::Unavailable: return "Live Activities are unavailable";
  case activities::Status::ForegroundRequired: return "Bring the app to the foreground";
  case activities::Status::InvalidArgument: return "Activity content is invalid";
  case activities::Status::Failed: return "System submission failed";
  }
  return "";
}

std::string Describe(activities::SubmissionResult result) {
  if (result.requested_presentation == activities::PresentationRequest::LiveActivity) return "Live Activity requested";
  if (result.requested_presentation == activities::PresentationRequest::Notification) return "Standard notification submitted";
  return StatusLabel(result.status);
}

activities::ActivityContent Snapshot(const Order& order, const Delivery& delivery) {
  return {
      .title = order.title,
      .stage = StageLabel(delivery.stage),
      .progress_percent = delivery.stage == Stage::Preparing ? 15u : 65u,
      .estimated_completion = Clock::time_point(delivery.eta),
      .stale_at = Clock::now() + 30min,
  };
}

Task<void> ApplyAction(std::shared_ptr<Preview> preview, std::size_t index, Action action) {
  auto& order = preview->orders[index];
  Delivery delivery = order.delivery;
  const bool in_progress = delivery.stage == Stage::Preparing || delivery.stage == Stage::OnTheWay;
  if (action == Action::Start && !in_progress) {
    if (delivery.stage == Stage::Delivered) {
      const auto final_status = co_await activities::EndAsync(Identifier(order, delivery));
      if (final_status == activities::Status::Failed) {
        order.status = StatusLabel(final_status);
        order.busy = false;
        co_return;
      }
    }
    ++delivery.generation;
    delivery.stage = Stage::Preparing;
    delivery.eta = std::chrono::duration_cast<std::chrono::seconds>((Clock::now() + 18min).time_since_epoch());
  } else if (action == Action::Advance) {
    delivery.stage = Stage::OnTheWay;
    delivery.eta = std::chrono::duration_cast<std::chrono::seconds>((Clock::now() + 8min).time_since_epoch());
  } else if (action == Action::Finish) {
    delivery.stage = Stage::Delivered;
    delivery.eta = {};
  }

  if (!co_await SaveDelivery(order.journal, delivery)) {
    order.status = "Could not save the order";
    order.busy = false;
    co_return;
  }
  order.delivery = delivery;
  auto identifier = Identifier(order, delivery);
  if (action == Action::Start) {
    auto submitted = co_await activities::StartAsync({
        .identifier = std::move(identifier),
        .activation_url = Uri{"huxerui-delivery-demo://orders/" + order.id},
        .content = Snapshot(order, delivery),
    });
    order.status = Describe(submitted);
  } else if (action == Action::Advance) {
    order.status = Describe(co_await activities::UpdateAsync(std::move(identifier), Snapshot(order, delivery)));
  } else {
    order.status = StatusLabel(co_await activities::EndAsync(std::move(identifier)));
  }
  order.busy = false;
}

void Act(const std::shared_ptr<Preview>& preview, std::size_t index, Action action) {
  auto& order = preview->orders[index];
  if (static_cast<bool>(order.busy)) return;
  order.busy = true;
  UseApplicationTaskScope().Launch(ApplyAction(preview, index, action));
}

Task<void> ReconcileDelivered(std::shared_ptr<Preview> preview) {
  for (auto& order : preview->orders) {
    const Delivery delivery = order.delivery;
    if (delivery.stage == Stage::Delivered) {
      (void)co_await activities::EndAsync(Identifier(order, delivery));
    }
  }
}

void RouteDelivery(const std::shared_ptr<Preview>& preview, const ApplicationActivation& activation) {
  const auto* link = std::get_if<UrlActivation>(&activation);
  if (!link || link->url.Scheme() != "huxerui-delivery-demo" || link->url.Authority() != "orders" ||
      link->url.Query() || link->url.Fragment()) {
    return;
  }
  for (std::size_t index = 0; index < preview->orders.size(); ++index) {
    const auto& order = preview->orders[index];
    if (order.delivery->generation != 0 && link->url.Path() == "/" + order.id) {
      preview->selected = index;
      return;
    }
  }
}

#if defined(__ANDROID__)
Task<void> RequestNotifications(std::shared_ptr<Preview> preview, LocalNotificationHandle notifications) {
  const auto permission = co_await notifications.RequestAuthorizationAsync();
  preview->authorization = permission == PermissionStatus::Granted ? "Notifications allowed"
                                                                   : "Check notification settings for this app";
}

void EnableNotifications(const std::shared_ptr<Preview>& preview) {
  UseApplicationTaskScope().Launch(RequestNotifications(preview, UseApplication().LocalNotifications()));
}
#endif

void InstallPreview(ApplicationContext& context) {
  const auto app = UseApplication();
  const auto directory = app.Directories().data_directory;
  auto preview = std::make_shared<Preview>(Preview{{
      Order{"D-1042", "Noodle delivery", directory.Child("delivery-D-1042.txt")},
      Order{"D-1078", "Bakery delivery", directory.Child("delivery-D-1078.txt")},
  }});
  for (auto& order : preview->orders) {
    order.delivery = LoadDelivery(order.journal);
  }
  context.Provide(preview);
  context.OnActivation([preview](ApplicationActivation activation) { RouteDelivery(preview, activation); });
  if (const auto& startup = app.StartupActivation()) {
    RouteDelivery(preview, *startup);
  }
  UseApplicationTaskScope().Launch(ReconcileDelivered(preview));
}

View OrderDetails(const std::shared_ptr<Preview>& preview, std::size_t index) {
  const auto& order = preview->orders[index];
  const Delivery delivery = order.delivery;
  const bool busy = order.busy;
  const bool ongoing = delivery.stage == Stage::Preparing || delivery.stage == Stage::OnTheWay;
  const std::string status = order.status;
  return Column {
    Button("All orders").OnClick([preview] { preview->selected = std::nullopt; }),
    Text(order.title, TextRole::Title),
    Text("Order " + order.id),
    Text(StageLabel(delivery.stage)),
    Button(ongoing ? "Start activity again" : "Start delivery")
        .OnClick([preview, index] { Act(preview, index, Action::Start); })
        .With(Enabled(!busy)),
    Button("Update stage and ETA")
        .OnClick([preview, index] { Act(preview, index, Action::Advance); })
        .With(Enabled(ongoing && !busy)),
    Button("Mark delivered and end")
        .OnClick([preview, index] { Act(preview, index, Action::Finish); })
        .With(Enabled(ongoing && !busy)),
    Text(status),
  }.With(Spacing(12), CrossAlign(CrossAxisAlignment::Stretch));
}

View OrderList(const std::shared_ptr<Preview>& preview) {
  Column list {
    Text("Deliveries", TextRole::Title),
#if defined(__ANDROID__)
    Button("Allow notifications").OnClick([preview] { EnableNotifications(preview); }),
    Text(static_cast<const std::string&>(preview->authorization)),
#endif
    Button("D-1042 · Noodle delivery").OnClick([preview] { preview->selected = 0; }),
    Button("D-1078 · Bakery delivery").OnClick([preview] { preview->selected = 1; }),
  };
  return std::move(list).With(Spacing(12), CrossAlign(CrossAxisAlignment::Stretch));
}

View App() {
  const auto preview = UseService<Preview>();
  const std::optional<std::size_t> selected = preview->selected;
  return ScrollView {
    (selected ? OrderDetails(preview, *selected) : OrderList(preview)).With(Padding(24)),
  };
}

} // namespace

const Application application{
    App,
    {
        .window = {.title = "LiveActivities Preview"},
        .application_hooks = {activities::Install, InstallPreview},
    }
};
