import ActivityKit
import LiveActivitiesAttributes
import SwiftUI
import WidgetKit

@main
struct DeliveryWidget: Widget {
    var body: some WidgetConfiguration {
        ActivityConfiguration(for: LiveActivityAttributes.self) { context in
            VStack(alignment: .leading, spacing: 8) {
                Text(context.state.title).font(.headline)
                if context.isStale {
                    Text("Waiting for an update").foregroundStyle(.secondary)
                } else {
                    Text(context.state.stage)
                    if let progress = context.state.progressPercent {
                        ProgressView(value: Double(progress), total: 100)
                    }
                    if let eta = context.state.estimatedCompletion {
                        Text("ETA \(eta, style: .time)")
                    }
                }
            }
            .padding()
            .widgetURL(context.attributes.activationURL)
        } dynamicIsland: { context in
            DynamicIsland {
                DynamicIslandExpandedRegion(.leading) {
                    Image(systemName: "takeoutbag.and.cup.and.straw")
                }
                DynamicIslandExpandedRegion(.trailing) {
                    if !context.isStale, let eta = context.state.estimatedCompletion {
                        Text(eta, style: .time).monospacedDigit()
                    }
                }
                DynamicIslandExpandedRegion(.bottom) {
                    VStack(alignment: .leading, spacing: 6) {
                        Text(context.state.title).font(.headline)
                        if context.isStale {
                            Text("Waiting for an update").foregroundStyle(.secondary)
                        } else {
                            Text(context.state.stage)
                            if let progress = context.state.progressPercent {
                                ProgressView(value: Double(progress), total: 100)
                            }
                        }
                    }
                }
            } compactLeading: {
                Image(systemName: "takeoutbag.and.cup.and.straw")
            } compactTrailing: {
                if context.isStale {
                    Image(systemName: "clock.badge.exclamationmark")
                } else if let eta = context.state.estimatedCompletion {
                    Text(eta, style: .time).monospacedDigit()
                }
            } minimal: {
                Image(systemName: "takeoutbag.and.cup.and.straw")
            }
            .widgetURL(context.attributes.activationURL)
        }
    }
}
