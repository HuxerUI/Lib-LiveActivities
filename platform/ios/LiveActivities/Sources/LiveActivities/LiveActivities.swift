import ActivityKit
import Foundation
import LiveActivitiesAttributes
import UIKit

/// Receives one owned bridge request for submission on the main actor.
@_cdecl("HUXLiveActivitiesSubmit")
public func submitLiveActivity(
    _ rawRequest: UnsafeRawPointer,
    _ completion: @escaping @convention(block) (NSString) -> Void
) {
    let request = Unmanaged<NSDictionary>.fromOpaque(rawRequest).takeUnretainedValue()
    MainActor.assumeIsolated {
        guard #available(iOS 16.2, *) else {
            completion("unavailable")
            return
        }
        LiveActivityBridge.submit(request, completion: completion)
    }
}

@available(iOS 16.2, *)
@MainActor
private enum LiveActivityBridge {
    typealias Presentation = Activity<LiveActivityAttributes>

    // ActivityKit update and end suspend, so the actor alone does not preserve submission order.
    private static var tail: Task<Void, Never>?

    static func submit(_ request: NSDictionary, completion: @escaping (NSString) -> Void) {
        let preceding = tail
        tail = Task {
            await preceding?.value
            completion(await apply(request) as NSString)
        }
    }

    private static func apply(_ request: NSDictionary) async -> String {
        guard (Bundle.main.object(forInfoDictionaryKey: "NSSupportsLiveActivities") as? Bool) == true else {
            return "unavailable"
        }
        guard let method = request["method"] as? String, let identifier = request["id"] as? String else {
            return "invalid-argument"
        }
        let activity = Presentation.activities.first {
            $0.attributes.identifier == identifier && ($0.activityState == .active || $0.activityState == .stale)
        }
        if method == "end" {
            await activity?.end(nil, dismissalPolicy: .immediate)
            return "accepted"
        }

        if !ActivityAuthorizationInfo().areActivitiesEnabled {
            return "unauthorized"
        }
        guard let content = content(from: request) else { return "invalid-argument" }
        switch method {
        case "start":
            if activity != nil { return "already-active" }
            guard UIApplication.shared.applicationState != .background else { return "foreground-required" }
            guard let route = request["url"] as? String, let url = URL(string: route), let scheme = url.scheme else {
                return "invalid-argument"
            }
            guard canOpenScheme(scheme) else { return "unavailable" }
            let attributes = LiveActivityAttributes(identifier: identifier, activationURL: url)
            guard fits(attributes, content.state) else { return "invalid-argument" }
            do {
                _ = try Presentation.request(attributes: attributes, content: content, pushType: nil)
                return "live"
            } catch let error as ActivityAuthorizationError {
                switch error {
                case .denied: return "unauthorized"
                case .visibility: return "foreground-required"
                case .attributesTooLarge: return "invalid-argument"
                case .unsupported, .unsupportedTarget, .unentitled: return "unavailable"
                default: return "failed"
                }
            } catch {
                return "failed"
            }
        case "update":
            guard let activity else { return "not-found" }
            guard fits(activity.attributes, content.state) else { return "invalid-argument" }
            await activity.update(content)
            return "live"
        default:
            return "invalid-argument"
        }
    }

    private static func content(from request: NSDictionary) -> ActivityContent<LiveActivityAttributes.ContentState>? {
        guard let title = request["title"] as? String, let stage = request["stage"] as? String else {
            return nil
        }
        let state = LiveActivityAttributes.ContentState(
            title: title,
            stage: stage,
            progressPercent: (request["progress"] as? NSNumber)?.intValue,
            estimatedCompletion: date(from: request["eta"])
        )
        return ActivityContent(state: state, staleDate: date(from: request["stale"]))
    }

    private static func date(from field: Any?) -> Date? {
        (field as? NSNumber).map { Date(timeIntervalSince1970: $0.doubleValue / 1_000) }
    }

    private static func canOpenScheme(_ scheme: String) -> Bool {
        let types = Bundle.main.object(forInfoDictionaryKey: "CFBundleURLTypes") as? [[String: Any]] ?? []
        return types.contains { type in
            let schemes = type["CFBundleURLSchemes"] as? [String] ?? []
            return schemes.contains { $0.caseInsensitiveCompare(scheme) == .orderedSame }
        }
    }

    private static func fits(
        _ attributes: LiveActivityAttributes, _ snapshot: LiveActivityAttributes.ContentState
    ) -> Bool {
        let encoder = JSONEncoder()
        guard let encodedAttributes = try? encoder.encode(attributes),
              let encodedSnapshot = try? encoder.encode(snapshot) else {
            return false
        }
        return encodedAttributes.count + encodedSnapshot.count <= 4_096
    }
}
