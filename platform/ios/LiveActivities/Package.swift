// swift-tools-version: 5.9

import PackageDescription

let package = Package(
    name: "LiveActivities",
    platforms: [.iOS(.v15)],
    products: [
        .library(name: "LiveActivities", targets: ["LiveActivities"]),
        .library(name: "LiveActivitiesAttributes", targets: ["LiveActivitiesAttributes"]),
    ],
    targets: [
        .target(name: "LiveActivities", dependencies: ["LiveActivitiesAttributes"]),
        .target(name: "LiveActivitiesAttributes"),
    ]
)
