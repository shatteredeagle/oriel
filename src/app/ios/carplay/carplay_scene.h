// SPDX-License-Identifier: MIT
// CarPlay audio scene (docs/ios/PLAN.md section 7). Compiled only with -DORIEL_CARPLAY=ON, which also needs Apple's
// "com.apple.developer.carplay-audio" entitlement on the provisioning profile (packaging/ios/CarPlay.entitlements,
// Info-CarPlay.plist.fragment). Not enabled in default builds: without the entitlement a CarPlay build does not install.
//
// The scene owns no playback logic. The app registers two callbacks at start-up (main.cpp, under ORIEL_CARPLAY):
//   - a catalog provider returning the rows of the "Continue" and "Library" lists (id, title, subtitle),
//   - a play handler that starts a book by id on the one PlayerController.
// Now Playing uses CPNowPlayingTemplate, which reads the MPNowPlayingInfoCenter data IosMediaSession already publishes.
#pragma once
#include <QString>
#include <QVector>
#include <functional>

namespace abp::carplay {

struct Row { QString id, title, subtitle; };
struct Catalog { QVector<Row> continueListening, library; };

void setCatalogProvider(std::function<Catalog()> provider);
void setPlayHandler(std::function<void(const QString &bookId)> handler);
// Call when the catalog changed (a sync finished): refreshes the lists if a CarPlay scene is connected.
void catalogChanged();

} // namespace abp::carplay
