import ActivityKit
import Foundation

/// Shared data schema for the application bridge and its Widget Extension.
@available(iOS 16.2, *)
public struct LiveActivityAttributes: ActivityAttributes {
    /// The display snapshot supplied by the most recent start or update.
    public struct ContentState: Codable, Hashable {
        /// Localized display title.
        public let title: String
        /// Localized stage description, or an empty string when omitted.
        public let stage: String
        /// Determinate completion percentage, or nil when omitted.
        public let progressPercent: Int?
        /// Absolute estimated completion time, or nil when omitted.
        public let estimatedCompletion: Date?

        /// Initializes a display snapshot.
        /// - Parameters:
        ///   - title: Localized display title.
        ///   - stage: Localized stage description.
        ///   - progressPercent: Optional completion percentage.
        ///   - estimatedCompletion: Optional absolute estimated completion time.
        public init(title: String, stage: String, progressPercent: Int?, estimatedCompletion: Date?) {
            self.title = title
            self.stage = stage
            self.progressPercent = progressPercent
            self.estimatedCompletion = estimatedCompletion
        }
    }

    /// Application-owned logical activity identifier.
    public let identifier: String
    /// Task route to apply to the Lock Screen and Dynamic Island presentations.
    public let activationURL: URL

    /// Creates the static attributes for a presentation.
    /// - Parameters:
    ///   - identifier: Stable logical activity identifier.
    ///   - activationURL: Application-owned URL to open when the presentation is tapped.
    public init(identifier: String, activationURL: URL) {
        self.identifier = identifier
        self.activationURL = activationURL
    }
}
