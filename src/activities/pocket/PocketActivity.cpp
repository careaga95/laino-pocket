#include "PocketActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>

#include "MappedInputManager.h"
#include "PocketList.h"
#include "PocketNotesStore.h"
#include "PocketPairingActivity.h"
#include "PocketPairingTransport.h"
#include "PocketSnapshotParser.h"
#include "PocketText.h"
#include "WifiCredentialStore.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/BookProgress.h"

namespace {

bool wifiConnected() { return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0); }

// Joining WiFi on its own is worth it only with a saved network and enough
// battery; the same 20% floor guards the sleep-time plugin join in main.cpp.
bool canJoinSavedWifi() {
  if (powerManager.getBatteryPercentage() < 20) return false;
  WIFI_STORE.loadFromFile();
  return WIFI_STORE.findCredential(WIFI_STORE.getLastConnectedSsid()).has_value();
}

// Joins the last saved network without the WiFi screen, for the quiet Home
// refresh. Blocks up to 10 s, like the sleep-time join in main.cpp.
bool joinSavedWifiQuietly() {
  WIFI_STORE.loadFromFile();
  const auto cred = WIFI_STORE.findCredential(WIFI_STORE.getLastConnectedSsid());
  if (!cred) return false;
  WiFi.mode(WIFI_STA);
  WiFi.begin(cred->ssid.c_str(), cred->password.c_str());
  const unsigned long deadline = millis() + 10000;
  while (!wifiConnected() && millis() < deadline) delay(100);
  if (wifiConnected()) return true;
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  return false;
}

bool currentUtcEpoch(uint64_t& epoch) {
  time_t now = 0;
  // An RTC that lost power reads near 2000; treat any pre-2024 time as unknown.
  constexpr time_t EARLIEST_PLAUSIBLE_UTC = 1704067200;  // 2024-01-01
  if (!halClock.utcEpoch(now) || now < EARLIEST_PLAUSIBLE_UTC) return false;
  epoch = static_cast<uint64_t>(now);
  return true;
}

void drawFitted(const GfxRenderer& renderer, const int font, const int x, const int y, const char* value,
                const int width, const EpdFontFamily::Style style = EpdFontFamily::REGULAR) {
  char buffer[160];
  const char* fitted = pocket::truncateToWidth(
      value, width, buffer, [&](const char* candidate) { return renderer.getTextWidth(font, candidate, style); });
  renderer.drawText(font, x, y, fitted, true, style);
}

constexpr int8_t READING_PROGRESS_NEW = -1;
constexpr int8_t READING_PROGRESS_LEGACY = -2;

int8_t loadReadingProgressPercent(const pocket::ReadingItem& item) {
  char path[96];
  if (!pocket::readingPath(item, path, sizeof(path))) return READING_PROGRESS_NEW;
  // Cold path: loads cached book metadata once per downloaded item.
  const int percent = loadBookProgress(std::string(path));
  return percent < 0 ? READING_PROGRESS_NEW : static_cast<int8_t>(percent);
}

}  // namespace

PocketActivity::~PocketActivity() {
  if (workerContext != nullptr) {
    workerContext->cancelled.store(true, std::memory_order_release);
    workerContext->lifecycle.requestCancel();
    workerContext->releaseReference();
    workerContext = nullptr;
  }
  if (readingWorkerContext != nullptr) {
    readingWorkerContext->cancelled.store(true, std::memory_order_release);
    readingWorkerContext->lifecycle.requestCancel();
    readingWorkerContext->releaseReference();
    readingWorkerContext = nullptr;
  }
  pocket::secureClear(&credential, sizeof(credential));
}

void PocketActivity::onEnter() {
  Activity::onEnter();
  const pocket::CacheOutcome outcome = cache.loadBest(snapshot);
  if (outcome.result == pocket::CacheResult::Success) {
    LOG_DBG("PKT", "snapshot slot=%s generation=%llu items=%u", pocket::cacheSlotName(outcome.slot),
            static_cast<unsigned long long>(outcome.generation), static_cast<unsigned>(snapshot.itemCount));
  } else {
    pocket::loadEmptySnapshot(snapshot);
    LOG_INF("PKT", "No valid v2 snapshot cache result=%s", pocket::cacheResultName(outcome.result));
  }
  view = View::Today;
  todaySelection = 0;
  sectionIndex = 0;
  itemIndex = 0;
  detailFromToday = false;
  sectionFromToday = false;
  readingIndex = 0;
  loadEmptyReadingManifest(readings);
  workerKind = WorkerKind::None;
  pendingNetworkAction = PendingNetworkAction::None;
  syncPlan.clear();
  initialRenderComplete = false;
  reloadCredential();
  if (entry == Entry::Readings) openReadings();
  autoSyncPending = canSync() && refreshDue() && (wifiConnected() || canJoinSavedWifi());
  requestUpdate();
}

void PocketActivity::onExit() {
  if (workerRunning) {
    if (workerContext != nullptr) {
      workerContext->cancelled.store(true, std::memory_order_release);
      workerContext->lifecycle.requestCancel();
    }
    if (readingWorkerContext != nullptr) {
      readingWorkerContext->cancelled.store(true, std::memory_order_release);
      readingWorkerContext->lifecycle.requestCancel();
    }
    LOG_ERR("PKT", "Activity exit requested before sync worker acknowledgement");
  }
  Activity::onExit();
}

void PocketActivity::reloadCredential() {
  pocket::secureClear(&credential, sizeof(credential));
  credentialNeedsAttention = false;
  const pocket::CredentialLoadResult loaded = credentialStore.load(credential);
  credentialPresent = loaded == pocket::CredentialLoadResult::Paired;
  if (loaded == pocket::CredentialLoadResult::CorruptRemoved) {
    LOG_INF("PKT", "Removed invalid credential blob");
  } else if (loaded == pocket::CredentialLoadResult::StorageError) {
    LOG_ERR("PKT", "Credential storage unavailable");
    syncNotice = SyncNotice::CacheFailure;
  } else if (loaded == pocket::CredentialLoadResult::RevokedTombstone) {
    syncNotice = SyncNotice::PairingNeedsAttention;
  }
}

void PocketActivity::openHari() {
  auto activity = makeUniqueNoThrow<PocketPairingActivity>(renderer, mappedInput);
  if (!activity) {
    LOG_ERR("PKT", "OOM: PocketPairingActivity");
    syncNotice = SyncNotice::LowMemory;
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(activity), [this](const ActivityResult&) {
    syncNotice = SyncNotice::None;
    reloadCredential();
    requestUpdate();
  });
}

void PocketActivity::requestSync() { requestNetworkAction(PendingNetworkAction::FullSync); }

void PocketActivity::requestReadingManifestSync() { requestNetworkAction(PendingNetworkAction::ReadingManifest); }

void PocketActivity::requestReadingDownload() { requestNetworkAction(PendingNetworkAction::ReadingDownload); }

void PocketActivity::requestNetworkAction(const PendingNetworkAction action) {
  if (!canSync() || workerRunning || syncPlan.active() || pendingNetworkAction != PendingNetworkAction::None) {
    if (!canSync() && !workerRunning) openHari();
    return;
  }
  if (wifiConnected()) {
    beginSync(action);
    return;
  }
  pendingNetworkAction = action;
  auto wifi = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput);
  if (!wifi) {
    pendingNetworkAction = PendingNetworkAction::None;
    syncNotice = SyncNotice::LowMemory;
    LOG_ERR("PKT", "OOM: WifiSelectionActivity");
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(wifi),
                         [this](const ActivityResult& result) { onWifiSelectionComplete(!result.isCancelled); });
}

void PocketActivity::onWifiSelectionComplete(const bool connected) {
  const PendingNetworkAction action = pendingNetworkAction;
  pendingNetworkAction = PendingNetworkAction::None;
  if (connected && canSync()) {
    beginSync(action);
  } else {
    if (canSync()) syncNotice = SyncNotice::NoWifi;
    requestUpdate();
  }
}

void PocketActivity::beginSync(const PendingNetworkAction action) {
  if (workerRunning || syncPlan.active() || !canSync()) return;
  syncFailureNotice = SyncNotice::None;
  syncCancelled = false;
  snapshotUpdated = false;
  openAfterDownload = false;
  switch (action) {
    case PendingNetworkAction::FullSync:
      syncPlan.startFull(pocket::pendingNoteCount() > 0);
      break;
    case PendingNetworkAction::ReadingManifest:
      syncPlan.startReadings();
      break;
    case PendingNetworkAction::ReadingDownload:
      if (view != View::ReadingList || readings.itemAt(readingIndex) == nullptr) return;
      syncPlan.startDownload(static_cast<uint8_t>(readingIndex));
      openAfterDownload = true;
      break;
    case PendingNetworkAction::None:
      return;
  }
  runNextSyncStep();
}

// Starts the plan's current step on a worker, or finishes the sync when nothing is left. Only one
// of snapshot and reading manifest is ever expanded in RAM, and neither while TLS runs.
void PocketActivity::runNextSyncStep() {
  while (syncPlan.active()) {
    const pocket::SyncStep step = syncPlan.current();
    bool started = false;
    if (step.kind == pocket::SyncStepKind::Snapshot) {
      started = startWorker();
    } else if (step.kind == pocket::SyncStepKind::Manifest) {
      started = startReadingWorker(pocket::ReadingWorkerOperation::Manifest, nullptr);
    } else if (step.kind == pocket::SyncStepKind::Apps) {
      started = startReadingWorker(pocket::ReadingWorkerOperation::Apps, nullptr);
    } else if (step.kind == pocket::SyncStepKind::Notes) {
      started = startReadingWorker(pocket::ReadingWorkerOperation::Notes, nullptr);
    } else {
      pocket::ReadingItem item{};
      if (!loadReadingItem(step.itemIndex, item)) {
        LOG_ERR("PKT", "Sync step item %u unavailable", static_cast<unsigned>(step.itemIndex));
        syncPlan.finishCurrent(pocket::SyncStepOutcome::Failed);
        continue;
      }
      started =
          startReadingWorker(step.kind == pocket::SyncStepKind::Download ? pocket::ReadingWorkerOperation::Download
                                                                         : pocket::ReadingWorkerOperation::ReadReceipt,
                             &item);
    }
    if (started) return;
    syncFailureNotice = SyncNotice::LowMemory;
    syncPlan.clear();
  }
  finishSync();
}

// Keeps the Laino Home frame (the framebuffer still holds it) and only swaps
// its button-hint strip for a one-line status, with a fast partial refresh.
void PocketActivity::renderRefreshStrip() {
  if (!autoSyncPending && !workerRunning) return;  // about to go Home: draw nothing
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int height = metrics.buttonHintsHeight;
  const int y = renderer.getScreenHeight() - height;
  renderer.fillRect(0, y, renderer.getScreenWidth(), height, false);
  renderer.drawLine(0, y, renderer.getScreenWidth(), y);
  renderer.drawCenteredText(SMALL_FONT_ID, y + (height - renderer.getLineHeight(SMALL_FONT_ID)) / 2,
                            tr(STR_LAINO_REFRESHING), true);
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

void PocketActivity::finishSync() {
  syncPlan.clear();
  if (view == View::ReadingList) {
    pocket::loadEmptySnapshot(snapshot);
    restoreCachedReadings();
    if (readingIndex >= readings.itemCount) readingIndex = readings.itemCount == 0 ? 0 : readings.itemCount - 1;
  } else {
    pocket::loadEmptyReadingManifest(readings);
    restoreCachedSnapshot();
    if (snapshotUpdated) {
      view = View::Today;
      todaySelection = 0;
      sectionIndex = 0;
      itemIndex = 0;
      detailFromToday = false;
    }
  }
  if (syncFailureNotice != SyncNotice::None)
    syncNotice = syncFailureNotice;
  else
    syncNotice = syncCancelled ? SyncNotice::None : SyncNotice::Updated;
  requestUpdate();
}

bool PocketActivity::loadReadingItem(const uint8_t index, pocket::ReadingItem& destination) {
  const pocket::ReadingItem* item = readings.itemAt(index);
  if (item != nullptr) {
    destination = *item;
    return true;
  }
  // The manifest is not expanded during a sync: read it from SD, copy one item, release it.
  pocket::ReadingManifest stored;
  if (readingCache.loadBest(stored).result != pocket::CacheResult::Success) return false;
  item = stored.itemAt(index);
  if (item == nullptr) return false;
  destination = *item;
  return true;
}

namespace {

// The ledger and its text are ~0.7 KB each: heap, not the loop task's stack.
constexpr size_t READ_RECEIPTS_TEXT_CAPACITY = pocket::READ_RECEIPTS_FILE_BYTES + 1;

void loadReadReceipts(pocket::ReadReceiptLedger& ledger) {
  if (!Storage.exists(pocket::READ_RECEIPTS_PATH)) return;
  auto text = makeUniqueNoThrow<char[]>(READ_RECEIPTS_TEXT_CAPACITY);
  if (!text) {
    LOG_ERR("PKT", "OOM: read receipts text");
    return;
  }
  const size_t length = Storage.readFileToBuffer(pocket::READ_RECEIPTS_PATH, text.get(), READ_RECEIPTS_TEXT_CAPACITY);
  ledger.parse(text.get(), length);
}

void saveReadReceipts(const pocket::ReadReceiptLedger& ledger) {
  auto text = makeUniqueNoThrow<char[]>(READ_RECEIPTS_TEXT_CAPACITY);
  if (!text) {
    LOG_ERR("PKT", "OOM: read receipts text");
    return;
  }
  size_t length = 0;
  if (!ledger.serialize(text.get(), READ_RECEIPTS_TEXT_CAPACITY, length)) return;
  if (!Storage.ensureDirectoryExists(pocket::READING_DIRECTORY)) return;
  HalFile file;
  if (!Storage.openFileForWrite("PKT", pocket::READ_RECEIPTS_PATH, file)) {
    LOG_ERR("PKT", "Read receipts not saved");
    return;
  }
  if (file.write(reinterpret_cast<const uint8_t*>(text.get()), length) != length) {
    LOG_ERR("PKT", "Read receipts short write");
  }
  file.flush();
  file.close();
}

}  // namespace

void PocketActivity::planReadingWork() {
  pocket::ReadingManifest stored;
  if (readingCache.loadBest(stored).result != pocket::CacheResult::Success) return;
  auto ledger = makeUniqueNoThrow<pocket::ReadReceiptLedger>();
  if (!ledger) {
    LOG_ERR("PKT", "OOM: read receipt ledger");
    return;
  }
  loadReadReceipts(*ledger);
  const uint8_t ledgerSize = ledger->size();
  ledger->retainOnly(stored);
  if (ledger->size() != ledgerSize) saveReadReceipts(*ledger);

  pocket::ReadingItemState states[pocket::MAX_READING_ITEMS]{};
  for (size_t index = 0; index < stored.itemCount; ++index) {
    const pocket::ReadingItem* item = stored.itemAt(index);
    if (item == nullptr) continue;
    states[index].downloaded = pocket::isReadingDownloaded(*item);
    const int8_t percent = states[index].downloaded ? loadReadingProgressPercent(*item) : READING_PROGRESS_NEW;
    states[index].progressPercent = percent < 0 ? 0 : static_cast<uint8_t>(percent);
    states[index].receiptSent = ledger->contains(item->id);
  }
  syncPlan.planReadingWork(states, stored.itemCount);
}

void PocketActivity::recordReadReceipt(const char* id) {
  auto ledger = makeUniqueNoThrow<pocket::ReadReceiptLedger>();
  if (!ledger) {
    LOG_ERR("PKT", "OOM: read receipt ledger");
    return;
  }
  loadReadReceipts(*ledger);
  if (ledger->add(id)) saveReadReceipts(*ledger);
}

// A failed step either ends the sync (offline, no memory, pairing rejected, cancelled) or only
// itself; the last failure is what the header shows when the sync ends.
void PocketActivity::finishFailedStep(const pocket::PocketClientOutcome& outcome, const bool download,
                                      const pocket::ReadingDownloadResult downloadResult) {
  pocket::SyncStepOutcome stepOutcome = pocket::SyncStepOutcome::Failed;
  if (outcome.result == pocket::PocketClientResult::Unauthorized ||
      outcome.result == pocket::PocketClientResult::Revoked) {
    credentialNeedsAttention = true;
    syncFailureNotice = SyncNotice::PairingNeedsAttention;
    stepOutcome = pocket::SyncStepOutcome::StopAll;
  } else if (outcome.result == pocket::PocketClientResult::Cancelled) {
    syncCancelled = true;
    stepOutcome = pocket::SyncStepOutcome::StopAll;
  } else if (download && (downloadResult == pocket::ReadingDownloadResult::HashMismatch ||
                          downloadResult == pocket::ReadingDownloadResult::LengthMismatch)) {
    syncFailureNotice = SyncNotice::IntegrityFailure;
  } else if (outcome.transport == pocket::GatewayTransportResult::LowMemory) {
    syncFailureNotice = SyncNotice::LowMemory;
    stepOutcome = pocket::SyncStepOutcome::StopAll;
  } else if (outcome.transport == pocket::GatewayTransportResult::NoWifi) {
    syncFailureNotice = SyncNotice::NoWifi;
    stepOutcome = pocket::SyncStepOutcome::StopAll;
  } else if (outcome.transport == pocket::GatewayTransportResult::StorageFailure) {
    syncFailureNotice = SyncNotice::CacheFailure;
  } else if (outcome.result == pocket::PocketClientResult::InvalidResponse) {
    syncFailureNotice = SyncNotice::InvalidData;
  } else {
    syncFailureNotice = download ? SyncNotice::DownloadFailed : SyncNotice::ServiceUnavailable;
  }
  syncPlan.finishCurrent(stepOutcome);
}

void PocketActivity::workerTrampoline(void* context) { runWorker(static_cast<pocket::BundleWorkerContext*>(context)); }

void PocketActivity::runWorker(pocket::BundleWorkerContext* context) {
  context->freeHeapBefore = ESP.getFreeHeap();
  {
    pocket::Esp32PocketGatewayTransport gateway;
    pocket::PairingClient client(gateway);
    char bearer[pocket::DEVICE_TOKEN_TEXT_BYTES + 1]{};
    if (!pocket::encodeBase64UrlToken(context->credential.token, sizeof(context->credential.token), bearer,
                                      sizeof(bearer))) {
      context->outcome = {pocket::PocketClientResult::InvalidResponse};
    } else {
      std::size_t jsonLength = 0;
      context->outcome = client.snapshot(bearer, context->cancelled, context->json, sizeof(context->json), jsonLength);
      context->jsonLength = static_cast<uint16_t>(jsonLength);
    }
    pocket::secureClear(bearer, sizeof(bearer));
  }
  context->stackMargin = static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr));
  context->freeHeapAfter = ESP.getFreeHeap();
  context->minimumFreeHeap = ESP.getMinFreeHeap();
  context->lifecycle.release();
  context->releaseReference();
  vTaskDelete(nullptr);
}

void PocketActivity::readingWorkerTrampoline(void* context) {
  runReadingWorker(static_cast<pocket::ReadingWorkerContext*>(context));
}

void PocketActivity::runReadingWorker(pocket::ReadingWorkerContext* context) {
  context->freeHeapBefore = ESP.getFreeHeap();
  {
    pocket::Esp32PocketGatewayTransport gateway;
    pocket::PairingClient client(gateway);
    char bearer[pocket::DEVICE_TOKEN_TEXT_BYTES + 1]{};
    if (!pocket::encodeBase64UrlToken(context->credential.token, sizeof(context->credential.token), bearer,
                                      sizeof(bearer))) {
      context->outcome = {pocket::PocketClientResult::InvalidResponse};
    } else if (context->operation == pocket::ReadingWorkerOperation::Manifest) {
      size_t jsonLength = 0;
      context->outcome =
          client.readingManifest(bearer, context->cancelled, context->json, sizeof(context->json), jsonLength);
      context->jsonLength = static_cast<uint16_t>(jsonLength);
    } else if (context->operation == pocket::ReadingWorkerOperation::Apps) {
      size_t jsonLength = 0;
      context->outcome = client.apps(bearer, context->cancelled, context->json, sizeof(context->json), jsonLength);
      context->jsonLength = static_cast<uint16_t>(jsonLength);
    } else if (context->operation == pocket::ReadingWorkerOperation::ReadReceipt) {
      context->outcome = client.readingRead(bearer, context->item, context->cancelled);
    } else if (context->operation == pocket::ReadingWorkerOperation::Notes) {
      context->outcome = client.notes(bearer, context->json, context->jsonLength, context->cancelled);
    } else {
      pocket::PocketReadingFileSink sink(context->item);
      context->outcome = client.readingContent(bearer, context->item, sink, context->cancelled);
      context->downloadResult = sink.result();
      if (context->downloadResult == pocket::ReadingDownloadResult::Success) {
        std::snprintf(context->downloadedPath, sizeof(context->downloadedPath), "%s", sink.path());
      }
    }
    pocket::secureClear(bearer, sizeof(bearer));
  }
  context->stackMargin = static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr));
  context->freeHeapAfter = ESP.getFreeHeap();
  context->minimumFreeHeap = ESP.getMinFreeHeap();
  context->lifecycle.release();
  context->releaseReference();
  vTaskDelete(nullptr);
}

bool PocketActivity::startWorker() {
  if (workerRunning || workerContext != nullptr || !canSync()) return false;
  // The verified snapshot remains durable on SD. Release its expanded in-memory representation before
  // allocating the network response and TLS task so the ESP32-C3 keeps the TLS safety margin.
  pocket::loadEmptySnapshot(snapshot);
  workerContext = new (std::nothrow) pocket::BundleWorkerContext();
  if (workerContext == nullptr) {
    LOG_ERR("PKT", "Failed to allocate bundle sync context");
    restoreCachedSnapshot();
    syncNotice = SyncNotice::LowMemory;
    requestUpdate();
    return false;
  }
  workerContext->credential = credential;
  if (!workerContext->lifecycle.begin()) {
    workerContext->releaseReference();
    workerContext = nullptr;
    restoreCachedSnapshot();
    syncNotice = SyncNotice::LowMemory;
    requestUpdate();
    return false;
  }
  workerRunning = true;
  workerKind = WorkerKind::Snapshot;
  syncNotice = SyncNotice::Updating;
  workerContext->addReference();
  if (xTaskCreate(workerTrampoline, "PocketSync", 8192, workerContext, 1, &workerHandle) == pdPASS) {
    requestUpdate();
    return true;
  }
  workerContext->lifecycle.launchFailed();
  workerContext->releaseReference();
  workerContext->releaseReference();
  workerContext = nullptr;
  workerRunning = false;
  workerKind = WorkerKind::None;
  restoreCachedSnapshot();
  syncNotice = SyncNotice::LowMemory;
  LOG_ERR("PKT", "Failed to create bundle sync worker");
  requestUpdate();
  return false;
}

bool PocketActivity::startReadingWorker(const pocket::ReadingWorkerOperation operation,
                                        const pocket::ReadingItem* item) {
  if (workerRunning || readingWorkerContext != nullptr || !canSync()) return false;
  const bool needsItem =
      operation == pocket::ReadingWorkerOperation::Download || operation == pocket::ReadingWorkerOperation::ReadReceipt;
  if (needsItem && item == nullptr) return false;
  pocket::ReadingItem selected{};
  if (item != nullptr) selected = *item;
  // Release both expanded documents before the TLS task: they stay durable on SD.
  loadEmptyReadingManifest(readings);
  pocket::loadEmptySnapshot(snapshot);
  readingWorkerContext = new (std::nothrow) pocket::ReadingWorkerContext();
  if (readingWorkerContext == nullptr) {
    restoreCachedReadings();
    syncNotice = SyncNotice::LowMemory;
    requestUpdate();
    return false;
  }
  readingWorkerContext->operation = operation;
  readingWorkerContext->credential = credential;
  readingWorkerContext->item = selected;
  if (operation == pocket::ReadingWorkerOperation::Notes) {
    const size_t length = pocket::loadNotesBody(readingWorkerContext->json, sizeof(readingWorkerContext->json));
    readingWorkerContext->jsonLength = static_cast<uint16_t>(length);
  }
  if (!readingWorkerContext->lifecycle.begin()) {
    readingWorkerContext->releaseReference();
    readingWorkerContext = nullptr;
    restoreCachedReadings();
    syncNotice = SyncNotice::LowMemory;
    requestUpdate();
    return false;
  }
  workerRunning = true;
  workerKind = WorkerKind::Reading;
  syncNotice = operation == pocket::ReadingWorkerOperation::Download ? SyncNotice::Downloading : SyncNotice::Updating;
  readingWorkerContext->addReference();
  if (xTaskCreate(readingWorkerTrampoline, "PocketReading", 8192, readingWorkerContext, 1, &workerHandle) == pdPASS) {
    requestUpdate();
    return true;
  }
  readingWorkerContext->lifecycle.launchFailed();
  readingWorkerContext->releaseReference();
  readingWorkerContext->releaseReference();
  readingWorkerContext = nullptr;
  workerRunning = false;
  workerKind = WorkerKind::None;
  restoreCachedReadings();
  syncNotice = SyncNotice::LowMemory;
  LOG_ERR("PKT", "Failed to create reading worker");
  requestUpdate();
  return false;
}

void PocketActivity::processWorkerResult() {
  if (!workerRunning || workerKind != WorkerKind::Snapshot || workerContext == nullptr ||
      !workerContext->lifecycle.ownerMayFinish()) {
    return;
  }

  const pocket::PocketClientOutcome outcome = workerContext->outcome;
  workerStackMargin = workerContext->stackMargin;
  const uint32_t freeHeapBefore = workerContext->freeHeapBefore;
  const uint32_t freeHeapAfter = workerContext->freeHeapAfter;
  const uint32_t minimumFreeHeap = workerContext->minimumFreeHeap;
  const bool succeeded = outcome.result == pocket::PocketClientResult::Success;
  pocket::CacheOutcome stored{};
  const uint16_t jsonLength = workerContext->jsonLength;
  if (succeeded && !exitAfterCancellation) stored = cache.store(workerContext->json, workerContext->jsonLength);
  workerContext->releaseReference();
  workerContext = nullptr;
  workerHandle = nullptr;
  workerRunning = false;
  workerKind = WorkerKind::None;

  if (exitAfterCancellation) {
    syncPlan.clear();
    exitAfterCancellation = false;
    onGoHome(HomeMenuItem::POCKET);
    return;
  }
  if (succeeded) {
    if (stored.result == pocket::CacheResult::Success) {
      snapshotUpdated = true;
      syncPlan.finishCurrent(pocket::SyncStepOutcome::Succeeded);
      LOG_INF("PKT", "Snapshot sync stored slot=%s generation=%llu bytes=%u stack_margin=%lu heap=%lu/%lu min=%lu",
              pocket::cacheSlotName(stored.slot), static_cast<unsigned long long>(stored.generation),
              static_cast<unsigned>(jsonLength), static_cast<unsigned long>(workerStackMargin),
              static_cast<unsigned long>(freeHeapBefore), static_cast<unsigned long>(freeHeapAfter),
              static_cast<unsigned long>(minimumFreeHeap));
    } else {
      syncFailureNotice = SyncNotice::CacheFailure;
      syncPlan.finishCurrent(pocket::SyncStepOutcome::Failed);
      LOG_ERR("PKT", "Snapshot cache update failed store=%s", pocket::cacheResultName(stored.result));
    }
  } else {
    LOG_ERR("PKT",
            "Snapshot sync failed result=%s transport=%s http=%d elapsed=%lu stack_margin=%lu heap=%lu/%lu min=%lu",
            pocket::pocketClientResultName(outcome.result), pocket::gatewayTransportResultName(outcome.transport),
            static_cast<int>(outcome.httpStatus), static_cast<unsigned long>(outcome.elapsedMs),
            static_cast<unsigned long>(workerStackMargin), static_cast<unsigned long>(freeHeapBefore),
            static_cast<unsigned long>(freeHeapAfter), static_cast<unsigned long>(minimumFreeHeap));
    finishFailedStep(outcome, false, pocket::ReadingDownloadResult::Pending);
  }
  runNextSyncStep();
}

void PocketActivity::processReadingWorkerResult() {
  if (!workerRunning || workerKind != WorkerKind::Reading || readingWorkerContext == nullptr ||
      !readingWorkerContext->lifecycle.ownerMayFinish()) {
    return;
  }
  const pocket::PocketClientOutcome outcome = readingWorkerContext->outcome;
  const pocket::ReadingWorkerOperation operation = readingWorkerContext->operation;
  const pocket::ReadingDownloadResult downloadResult = readingWorkerContext->downloadResult;
  char itemId[pocket::MAX_READING_ID_BYTES + 1];
  std::snprintf(itemId, sizeof(itemId), "%s", readingWorkerContext->item.id);
  workerStackMargin = readingWorkerContext->stackMargin;
  const uint32_t freeHeapBefore = readingWorkerContext->freeHeapBefore;
  const uint32_t freeHeapAfter = readingWorkerContext->freeHeapAfter;
  const uint32_t minimumFreeHeap = readingWorkerContext->minimumFreeHeap;
  const bool succeeded = outcome.result == pocket::PocketClientResult::Success;
  const uint16_t jsonLength = readingWorkerContext->jsonLength;
  pocket::CacheOutcome stored{};
  if (operation == pocket::ReadingWorkerOperation::Manifest && succeeded && !exitAfterCancellation) {
    stored = readingCache.store(readingWorkerContext->json, readingWorkerContext->jsonLength);
  } else if (operation == pocket::ReadingWorkerOperation::Apps && succeeded && !exitAfterCancellation) {
    stored = appsCache.store(readingWorkerContext->json, readingWorkerContext->jsonLength);
  }
  char downloadedPath[sizeof(readingWorkerContext->downloadedPath)];
  std::snprintf(downloadedPath, sizeof(downloadedPath), "%s", readingWorkerContext->downloadedPath);
  readingWorkerContext->releaseReference();
  readingWorkerContext = nullptr;
  workerHandle = nullptr;
  workerRunning = false;
  workerKind = WorkerKind::None;

  if (exitAfterCancellation) {
    syncPlan.clear();
    exitAfterCancellation = false;
    onGoHome(HomeMenuItem::POCKET);
    return;
  }

  if (operation == pocket::ReadingWorkerOperation::Manifest && succeeded) {
    if (stored.result == pocket::CacheResult::Success) {
      syncPlan.finishCurrent(pocket::SyncStepOutcome::Succeeded);
      planReadingWork();
      LOG_INF("PKT", "Reading manifest stored slot=%s generation=%llu bytes=%u stack_margin=%lu heap=%lu/%lu min=%lu",
              pocket::cacheSlotName(stored.slot), static_cast<unsigned long long>(stored.generation),
              static_cast<unsigned>(jsonLength), static_cast<unsigned long>(workerStackMargin),
              static_cast<unsigned long>(freeHeapBefore), static_cast<unsigned long>(freeHeapAfter),
              static_cast<unsigned long>(minimumFreeHeap));
    } else {
      syncFailureNotice = SyncNotice::CacheFailure;
      syncPlan.finishCurrent(pocket::SyncStepOutcome::Failed);
      LOG_ERR("PKT", "Reading manifest cache failed store=%s", pocket::cacheResultName(stored.result));
    }
    runNextSyncStep();
    return;
  }

  if (operation == pocket::ReadingWorkerOperation::Apps) {
    // An older Hari has no apps route (404): nothing to show, and not a failure.
    if (succeeded && stored.result != pocket::CacheResult::Success) {
      LOG_ERR("PKT", "Apps cache failed store=%s", pocket::cacheResultName(stored.result));
      syncPlan.finishCurrent(pocket::SyncStepOutcome::Failed);
    } else if (succeeded || outcome.httpStatus == 404) {
      syncPlan.finishCurrent(pocket::SyncStepOutcome::Succeeded);
    } else {
      LOG_ERR("PKT", "Apps sync failed result=%s http=%d", pocket::pocketClientResultName(outcome.result),
              static_cast<int>(outcome.httpStatus));
      finishFailedStep(outcome, false, downloadResult);
    }
    runNextSyncStep();
    return;
  }

  if (operation == pocket::ReadingWorkerOperation::Download && succeeded &&
      downloadResult == pocket::ReadingDownloadResult::Success) {
    LOG_INF("PKT", "Reading download verified stack_margin=%lu heap=%lu/%lu min=%lu",
            static_cast<unsigned long>(workerStackMargin), static_cast<unsigned long>(freeHeapBefore),
            static_cast<unsigned long>(freeHeapAfter), static_cast<unsigned long>(minimumFreeHeap));
    if (openAfterDownload) {
      syncPlan.clear();
      activityManager.goToReader(downloadedPath);
      return;
    }
    syncPlan.finishCurrent(pocket::SyncStepOutcome::Succeeded);
    runNextSyncStep();
    return;
  }

  if (operation == pocket::ReadingWorkerOperation::Notes) {
    // Hari files each note once, so a retried upload after a lost answer is harmless.
    if (succeeded) {
      pocket::clearNotes();
      syncPlan.finishCurrent(pocket::SyncStepOutcome::Succeeded);
    } else {
      LOG_ERR("PKT", "Notes upload failed result=%s http=%d", pocket::pocketClientResultName(outcome.result),
              static_cast<int>(outcome.httpStatus));
      finishFailedStep(outcome, false, downloadResult);
    }
    runNextSyncStep();
    return;
  }

  // Hari answers 404 when the item is already gone (removed after an earlier receipt).
  const bool receiptDone = operation == pocket::ReadingWorkerOperation::ReadReceipt &&
                           (succeeded || (outcome.httpStatus == 404 && std::strcmp(outcome.error, "not_found") == 0));
  if (receiptDone) {
    recordReadReceipt(itemId);
    syncPlan.finishCurrent(pocket::SyncStepOutcome::Succeeded);
    runNextSyncStep();
    return;
  }

  LOG_ERR("PKT",
          "Reading operation failed op=%u result=%s transport=%s download=%s http=%d stack_margin=%lu "
          "heap=%lu/%lu min=%lu",
          static_cast<unsigned>(operation), pocket::pocketClientResultName(outcome.result),
          pocket::gatewayTransportResultName(outcome.transport), pocket::readingDownloadResultName(downloadResult),
          static_cast<int>(outcome.httpStatus), static_cast<unsigned long>(workerStackMargin),
          static_cast<unsigned long>(freeHeapBefore), static_cast<unsigned long>(freeHeapAfter),
          static_cast<unsigned long>(minimumFreeHeap));
  finishFailedStep(outcome, operation == pocket::ReadingWorkerOperation::Download, downloadResult);
  runNextSyncStep();
}

void PocketActivity::restoreCachedSnapshot() {
  const pocket::CacheOutcome restored = cache.loadBest(snapshot);
  if (restored.result != pocket::CacheResult::Success) pocket::loadEmptySnapshot(snapshot);
}

void PocketActivity::restoreCachedReadings() {
  const pocket::CacheOutcome restored = readingCache.loadBest(readings);
  if (restored.result != pocket::CacheResult::Success) pocket::loadEmptyReadingManifest(readings);
  refreshReadingLocalState();
}

void PocketActivity::refreshReadingLocalState() {
  std::fill(std::begin(readingLocal), std::end(readingLocal), false);
  std::fill(std::begin(readingProgressPercent), std::end(readingProgressPercent), READING_PROGRESS_NEW);
  for (size_t index = 0; index < readings.itemCount; ++index) {
    const auto* item = readings.itemAt(index);
    readingLocal[index] = item != nullptr && pocket::isReadingDownloaded(*item);
    if (readingLocal[index]) readingProgressPercent[index] = loadReadingProgressPercent(*item);
  }
}

bool PocketActivity::refreshDue() const {
  if (snapshot.fixture || snapshot.refreshAfterEpoch == 0) return true;
  uint64_t now = 0;
  return currentUtcEpoch(now) && now >= snapshot.refreshAfterEpoch;
}

void PocketActivity::cancelWorkerAndExit() {
  if (workerContext == nullptr && readingWorkerContext == nullptr) return;
  exitAfterCancellation = true;
  if (workerContext != nullptr) {
    workerContext->cancelled.store(true, std::memory_order_release);
    workerContext->lifecycle.requestCancel();
  }
  if (readingWorkerContext != nullptr) {
    readingWorkerContext->cancelled.store(true, std::memory_order_release);
    readingWorkerContext->lifecycle.requestCancel();
  }
  requestUpdate();
}

void PocketActivity::loop() {
  processWorkerResult();
  processReadingWorkerResult();
  if (workerRunning) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) cancelWorkerAndExit();
    return;
  }

  if (autoSyncPending && initialRenderComplete) {
    autoSyncPending = false;
    if (entry == Entry::RefreshHome && !wifiConnected() && !joinSavedWifiQuietly()) {
      onGoHome();
      return;
    }
    requestSync();
    return;
  }
  // A quiet Home refresh that cannot sync (no WiFi, low battery, not due) or
  // has finished hands straight back to Home, which redraws from the caches.
  if (entry == Entry::RefreshHome && initialRenderComplete && !workerRunning && !syncPlan.active()) {
    onGoHome();
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    goBack();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (view == View::ReadingList)
      openSelectedReading();
    else if (!canSync())
      openHari();
    else
      openSelection();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Left)) {
    if (view == View::Today)
      openSections();
    else
      goToday();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Right)) {
    if (canSync())
      view == View::ReadingList ? requestReadingManifestSync() : requestSync();
    else
      openHari();
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Up)) {
    RenderLock lock;
    moveSelection(-1);
  } else if (mappedInput.wasReleased(MappedInputManager::Button::Down)) {
    RenderLock lock;
    moveSelection(1);
  } else {
    return;
  }
  requestUpdate();
}

const pocket::SnapshotSection* PocketActivity::selectedSection() const { return snapshot.sectionAt(sectionIndex); }

const pocket::SnapshotItem* PocketActivity::selectedItem() const {
  const auto* section = selectedSection();
  return section == nullptr ? nullptr : snapshot.itemAt(*section, itemIndex);
}

size_t PocketActivity::todayItemCount() const { return static_cast<size_t>(TodaySlot::Count); }

pocket::SnapshotSectionId PocketActivity::todaySectionIdAt(const size_t index) const {
  switch (static_cast<TodaySlot>(index)) {
    case TodaySlot::NextMeeting:
      return pocket::SnapshotSectionId::Agenda;
    case TodaySlot::TopPriority:
      return pocket::SnapshotSectionId::Tasks;
    case TodaySlot::Waiting:
      return pocket::SnapshotSectionId::Waiting;
    case TodaySlot::Owe:
      return pocket::SnapshotSectionId::Owe;
    case TodaySlot::Count:
      break;
  }
  return pocket::SnapshotSectionId::Agenda;
}

const pocket::SnapshotSection* PocketActivity::sectionForId(const pocket::SnapshotSectionId id) const {
  for (size_t index = 0; index < snapshot.sectionCount; ++index) {
    const auto* section = snapshot.sectionAt(index);
    if (section != nullptr && section->id == id) return section;
  }
  return nullptr;
}

const pocket::SnapshotItem* PocketActivity::todayItemAt(const size_t index) const {
  switch (static_cast<TodaySlot>(index)) {
    case TodaySlot::NextMeeting:
      return snapshot.nextMeeting();
    case TodaySlot::TopPriority:
      return snapshot.priorityAt(0);
    case TodaySlot::Waiting: {
      const auto* section = sectionForId(pocket::SnapshotSectionId::Waiting);
      return section == nullptr ? nullptr : snapshot.itemAt(*section, 0);
    }
    case TodaySlot::Owe: {
      const auto* section = sectionForId(pocket::SnapshotSectionId::Owe);
      return section == nullptr ? nullptr : snapshot.itemAt(*section, 0);
    }
    case TodaySlot::Count:
      return nullptr;
  }
  return nullptr;
}

const pocket::SnapshotItem* PocketActivity::selectedTodayItem() const { return todayItemAt(todaySelection); }

const char* PocketActivity::todaySlotLabel(const size_t index) const {
  switch (static_cast<TodaySlot>(index)) {
    case TodaySlot::NextMeeting:
      return tr(STR_POCKET_NEXT_MEETING);
    case TodaySlot::TopPriority:
      return tr(STR_POCKET_TOP_PRIORITY);
    case TodaySlot::Waiting:
      return tr(STR_POCKET_WAITING);
    case TodaySlot::Owe:
      return tr(STR_POCKET_OWE);
    case TodaySlot::Count:
      return "";
  }
  return "";
}

const char* PocketActivity::todayEmptyLabel(const size_t index) const {
  switch (static_cast<TodaySlot>(index)) {
    case TodaySlot::NextMeeting:
      return tr(STR_POCKET_NO_UPCOMING_MEETING);
    case TodaySlot::TopPriority:
      return tr(STR_POCKET_NO_TOP_PRIORITY);
    case TodaySlot::Waiting:
      return tr(STR_POCKET_NOTHING_WAITING);
    case TodaySlot::Owe:
      return tr(STR_POCKET_NOTHING_OWED);
    case TodaySlot::Count:
      return "";
  }
  return "";
}

bool PocketActivity::canOpenTodaySelection() const {
  return selectedTodayItem() != nullptr || sectionForId(todaySectionIdAt(todaySelection)) != nullptr;
}

bool PocketActivity::selectSection(const pocket::SnapshotSectionId id) {
  for (size_t candidate = 0; candidate < snapshot.sectionCount; ++candidate) {
    const auto* section = snapshot.sectionAt(candidate);
    if (section == nullptr || section->id != id) continue;
    sectionIndex = candidate;
    itemIndex = 0;
    return true;
  }
  return false;
}

bool PocketActivity::selectItem(const pocket::SnapshotItem* item) {
  if (item == nullptr) return false;
  for (size_t candidateSection = 0; candidateSection < snapshot.sectionCount; ++candidateSection) {
    const auto* section = snapshot.sectionAt(candidateSection);
    if (section == nullptr) continue;
    for (size_t candidateItem = 0; candidateItem < section->itemCount; ++candidateItem) {
      if (snapshot.itemAt(*section, candidateItem) != item) continue;
      sectionIndex = candidateSection;
      itemIndex = candidateItem;
      return true;
    }
  }
  return false;
}

void PocketActivity::moveSelection(const int delta) {
  if (view == View::Detail) return;
  syncNotice = SyncNotice::None;
  size_t* selection = nullptr;
  size_t count = 0;
  if (view == View::Today) {
    selection = &todaySelection;
    count = todayItemCount();
  } else if (view == View::ReadingList) {
    selection = &readingIndex;
    count = readings.itemCount;
  } else if (view == View::Sections) {
    selection = &sectionIndex;
    count = snapshot.sectionCount + 1;
  } else {
    selection = &itemIndex;
    const auto* section = selectedSection();
    count = section == nullptr ? 0 : section->itemCount;
  }
  if (selection == nullptr) return;
  if (delta < 0 && *selection > 0)
    --*selection;
  else if (delta > 0 && *selection + 1 < count)
    ++*selection;
}

void PocketActivity::openSelection() {
  syncNotice = SyncNotice::None;
  if (view == View::Today) {
    const auto* item = selectedTodayItem();
    if (item != nullptr) {
      if (!selectItem(item)) return;
      detailFromToday = true;
      sectionFromToday = false;
      view = View::Detail;
    } else {
      if (!selectSection(todaySectionIdAt(todaySelection))) return;
      detailFromToday = false;
      sectionFromToday = true;
      view = View::Section;
    }
  } else if (view == View::Sections) {
    if (sectionIndex == snapshot.sectionCount) {
      openReadings();
      return;
    }
    if (selectedSection() == nullptr) return;
    itemIndex = 0;
    sectionFromToday = false;
    view = View::Section;
  } else if (view == View::Section && selectedItem() != nullptr) {
    detailFromToday = false;
    view = View::Detail;
  } else {
    return;
  }
  requestUpdate();
}

void PocketActivity::openReadings() {
  pocket::loadEmptySnapshot(snapshot);
  restoreCachedReadings();
  if (readingIndex >= readings.itemCount) readingIndex = 0;
  view = View::ReadingList;
  syncNotice = SyncNotice::None;
  requestUpdate();
}

bool PocketActivity::selectedReadingDownloaded() const {
  return readingIndex < readings.itemCount && readingLocal[readingIndex];
}

void PocketActivity::openSelectedReading() {
  syncNotice = SyncNotice::None;
  const auto* item = readings.itemAt(readingIndex);
  if (item == nullptr) return;
  if (selectedReadingDownloaded()) {
    char path[96];
    if (pocket::readingPath(*item, path, sizeof(path))) activityManager.goToReader(path);
    return;
  }
  if (!canSync()) {
    openHari();
    return;
  }
  requestReadingDownload();
}

void PocketActivity::goBack() {
  syncNotice = SyncNotice::None;
  if (view == View::ReadingList && entry == Entry::Readings) {
    onGoHome(HomeMenuItem::POCKET);
  } else if (view == View::ReadingList) {
    pocket::loadEmptyReadingManifest(readings);
    restoreCachedSnapshot();
    sectionIndex = snapshot.sectionCount;
    view = View::Sections;
    requestUpdate();
  } else if (view == View::Detail) {
    view = detailFromToday ? View::Today : View::Section;
    detailFromToday = false;
    requestUpdate();
  } else if (view == View::Section) {
    view = sectionFromToday ? View::Today : View::Sections;
    sectionFromToday = false;
    requestUpdate();
  } else if (view == View::Sections) {
    view = View::Today;
    requestUpdate();
  } else {
    onGoHome(HomeMenuItem::POCKET);
  }
}

void PocketActivity::openSections() {
  if (view != View::Today) return;
  view = View::Sections;
  sectionFromToday = false;
  syncNotice = SyncNotice::None;
  requestUpdate();
}

void PocketActivity::goToday() {
  if (view == View::Today) return;
  if (view == View::ReadingList) {
    pocket::loadEmptyReadingManifest(readings);
    restoreCachedSnapshot();
  }
  view = View::Today;
  if (todaySelection >= todayItemCount()) todaySelection = 0;
  detailFromToday = false;
  sectionFromToday = false;
  syncNotice = SyncNotice::None;
  requestUpdate();
}

const char* PocketActivity::headerLabel() const {
  switch (syncNotice) {
    case SyncNotice::Updating:
      return tr(STR_POCKET_SYNCING);
    case SyncNotice::Updated:
      return tr(STR_POCKET_SYNCED);
    case SyncNotice::NoWifi:
      return tr(STR_POCKET_SYNC_NO_WIFI);
    case SyncNotice::LowMemory:
      return tr(STR_POCKET_SYNC_LOW_MEMORY);
    case SyncNotice::ServiceUnavailable:
      return tr(STR_POCKET_SYNC_UNAVAILABLE);
    case SyncNotice::InvalidData:
      return tr(STR_POCKET_SYNC_INVALID_DATA);
    case SyncNotice::CacheFailure:
      return tr(STR_POCKET_SYNC_CACHE_FAILED);
    case SyncNotice::PairingNeedsAttention:
      return tr(STR_POCKET_SYNC_NEEDS_PAIRING);
    case SyncNotice::Downloading:
      return tr(STR_POCKET_DOWNLOADING);
    case SyncNotice::DownloadFailed:
      return tr(STR_POCKET_DOWNLOAD_FAILED);
    case SyncNotice::IntegrityFailure:
      return tr(STR_POCKET_INTEGRITY_FAILED);
    case SyncNotice::None:
      return tr(STR_LAINO_POCKET);
  }
  return tr(STR_LAINO_POCKET);
}

const char* PocketActivity::sectionLabel(const pocket::SnapshotSection& section) const {
  switch (section.id) {
    case pocket::SnapshotSectionId::Agenda:
      return tr(STR_POCKET_AGENDA);
    case pocket::SnapshotSectionId::Tasks:
      return tr(STR_POCKET_TASKS);
    case pocket::SnapshotSectionId::Waiting:
      return tr(STR_POCKET_WAITING);
    case pocket::SnapshotSectionId::Owe:
      return tr(STR_POCKET_OWE);
  }
  return section.label;
}

void PocketActivity::formatFreshness(char* buffer, const size_t capacity) const {
  if (capacity == 0) return;
  if (snapshot.fixture || snapshot.generatedAtEpoch == 0) {
    std::snprintf(buffer, capacity, "%s", tr(STR_POCKET_NOT_SYNCED_HINT));
    return;
  }
  uint64_t now = 0;
  if (!currentUtcEpoch(now)) {
    std::snprintf(buffer, capacity, tr(STR_POCKET_TIME_UNAVAILABLE_FORMAT),
                  pocket::snapshotHasPartialSource(snapshot) ? tr(STR_POCKET_PARTIAL) : tr(STR_POCKET_SAVED_OFFLINE));
    return;
  }
  const uint64_t ageMinutes = now > snapshot.generatedAtEpoch ? (now - snapshot.generatedAtEpoch) / 60ULL : 0;
  const char* state = pocket::snapshotHasPartialSource(snapshot) ? tr(STR_POCKET_PARTIAL)
                      : ageMinutes >= 120                        ? tr(STR_POCKET_STALE)
                                                                 : tr(STR_POCKET_UPDATED);
  if (ageMinutes < 60)
    std::snprintf(buffer, capacity, tr(STR_POCKET_FRESH_MINUTES_FORMAT), state,
                  static_cast<unsigned long long>(ageMinutes));
  else
    std::snprintf(buffer, capacity, tr(STR_POCKET_FRESH_HOURS_FORMAT), state,
                  static_cast<unsigned long long>(ageMinutes / 60ULL));
}

void PocketActivity::formatReadingFreshness(char* buffer, const size_t capacity) const {
  if (capacity == 0) return;
  if (readings.generatedAtEpoch == 0) {
    std::snprintf(buffer, capacity, "%s", tr(STR_POCKET_NOT_SYNCED_HINT));
    return;
  }
  uint64_t now = 0;
  if (!currentUtcEpoch(now)) {
    std::snprintf(buffer, capacity, tr(STR_POCKET_TIME_UNAVAILABLE_FORMAT), tr(STR_POCKET_SAVED_OFFLINE));
    return;
  }
  const uint64_t ageMinutes = now > readings.generatedAtEpoch ? (now - readings.generatedAtEpoch) / 60ULL : 0;
  const char* state = ageMinutes >= 120 ? tr(STR_POCKET_STALE) : tr(STR_POCKET_UPDATED);
  if (ageMinutes < 60)
    std::snprintf(buffer, capacity, tr(STR_POCKET_FRESH_MINUTES_FORMAT), state,
                  static_cast<unsigned long long>(ageMinutes));
  else
    std::snprintf(buffer, capacity, tr(STR_POCKET_FRESH_HOURS_FORMAT), state,
                  static_cast<unsigned long long>(ageMinutes / 60ULL));
}

void PocketActivity::renderToday(const Rect& content) {
  uint32_t totals[pocket::MAX_SNAPSHOT_SECTIONS]{};
  for (size_t index = 0; index < snapshot.sectionCount; ++index) {
    const auto* section = snapshot.sectionAt(index);
    if (section != nullptr) totals[static_cast<size_t>(section->id)] = section->total;
  }
  char leftCounts[64];
  char rightCounts[64];
  std::snprintf(leftCounts, sizeof(leftCounts), tr(STR_POCKET_TODAY_AGENDA_TASKS_FORMAT),
                static_cast<unsigned long>(totals[static_cast<size_t>(pocket::SnapshotSectionId::Agenda)]),
                static_cast<unsigned long>(totals[static_cast<size_t>(pocket::SnapshotSectionId::Tasks)]));
  std::snprintf(rightCounts, sizeof(rightCounts), tr(STR_POCKET_TODAY_WAITING_OWE_FORMAT),
                static_cast<unsigned long>(totals[static_cast<size_t>(pocket::SnapshotSectionId::Waiting)]),
                static_cast<unsigned long>(totals[static_cast<size_t>(pocket::SnapshotSectionId::Owe)]));

  const auto& metrics = UITheme::getInstance().getMetrics();
  const int summaryHeight = metrics.tabBarHeight;
  GUI.drawSubHeader(renderer, Rect{content.x, content.y, content.width, summaryHeight}, leftCounts, rightCounts);
  const Rect list{content.x, content.y + summaryHeight, content.width, std::max(0, content.height - summaryHeight)};
  const size_t count = todayItemCount();

  pocket::drawList(
      renderer, list, count, static_cast<int>(todaySelection),
      [this](const int index) -> std::string { return todaySlotLabel(static_cast<size_t>(index)); },
      [this](const int index) -> std::string {
        const auto* item = todayItemAt(static_cast<size_t>(index));
        return item == nullptr ? todayEmptyLabel(static_cast<size_t>(index)) : item->title;
      });
}

void PocketActivity::renderSections(const Rect& content) {
  pocket::drawList(
      renderer, content, snapshot.sectionCount + 1, static_cast<int>(sectionIndex),
      [this](const int index) -> std::string {
        if (static_cast<size_t>(index) == snapshot.sectionCount) return tr(STR_POCKET_READING);
        const auto* section = snapshot.sectionAt(index);
        return section == nullptr ? "" : sectionLabel(*section);
      },
      [this](const int index) -> std::string {
        if (static_cast<size_t>(index) == snapshot.sectionCount) {
          return tr(STR_POCKET_AVAILABLE);
        }
        const auto* section = snapshot.sectionAt(index);
        const auto* first = section == nullptr ? nullptr : snapshot.itemAt(*section, 0);
        return first == nullptr ? tr(STR_POCKET_NOTHING_OPEN) : first->title;
      },
      [this](const int index) -> std::string {
        const auto* section = snapshot.sectionAt(index);
        return section == nullptr ? "" : std::to_string(section->total);
      });
}

void PocketActivity::renderSection(const Rect& content) {
  const auto* section = selectedSection();
  if (section == nullptr || section->itemCount == 0) {
    UITheme::drawCenteredText(renderer, content, UI_10_FONT_ID, content.y + content.height / 2,
                              tr(STR_POCKET_NOTHING_OPEN), true);
    return;
  }
  pocket::drawList(
      renderer, content, section->itemCount, static_cast<int>(itemIndex),
      [this, section](const int index) -> std::string {
        const auto* item = snapshot.itemAt(*section, index);
        return item == nullptr ? "" : item->title;
      },
      [this, section](const int index) -> std::string {
        const auto* item = snapshot.itemAt(*section, index);
        return item == nullptr ? "" : item->subtitle;
      });
}

void PocketActivity::renderDetail(const Rect& content) {
  const auto* item = selectedItem();
  if (item == nullptr) return;
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int x = content.x + metrics.contentSidePadding;
  const int width = content.width - metrics.contentSidePadding * 2;
  int y = content.y + metrics.verticalSpacing;
  drawFitted(renderer, UI_12_FONT_ID, x, y, item->title, width, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(UI_12_FONT_ID) + metrics.verticalSpacing;
  drawFitted(renderer, UI_10_FONT_ID, x, y, item->subtitle, width);
  y += renderer.getLineHeight(UI_10_FONT_ID) + metrics.verticalSpacing * 2;
  for (size_t index = 0; index < item->detailCount; ++index) {
    drawFitted(renderer, UI_10_FONT_ID, x, y, item->detail[index], width);
    y += renderer.getLineHeight(UI_10_FONT_ID) + metrics.verticalSpacing;
  }
}

void PocketActivity::renderReadings(const Rect& content) {
  if (readings.itemCount == 0) {
    const int center = content.y + content.height / 2;
    UITheme::drawCenteredText(renderer, content, UI_12_FONT_ID, center - renderer.getLineHeight(UI_12_FONT_ID),
                              tr(STR_POCKET_NO_READINGS), true);
    UITheme::drawCenteredText(renderer, content, UI_10_FONT_ID, center + renderer.getLineHeight(UI_10_FONT_ID),
                              tr(STR_POCKET_NO_READINGS_HINT), true);
    return;
  }
  pocket::drawList(
      renderer, content, readings.itemCount, static_cast<int>(readingIndex),
      [this](const int index) -> std::string {
        const auto* item = readings.itemAt(index);
        return item == nullptr ? "" : item->title;
      },
      [this](const int index) -> std::string {
        const auto* item = readings.itemAt(index);
        if (item == nullptr) return "";
        char progress[40];
        const char* state = nullptr;
        if (!readingLocal[index]) {
          state = tr(STR_POCKET_AVAILABLE);
        } else if (readingProgressPercent[index] == READING_PROGRESS_NEW) {
          state = tr(STR_POCKET_NEW);
        } else if (readingProgressPercent[index] == READING_PROGRESS_LEGACY) {
          state = tr(STR_POCKET_IN_PROGRESS);
        } else if (readingProgressPercent[index] >= 100) {
          state = tr(STR_POCKET_FINISHED);
        } else {
          std::snprintf(progress, sizeof(progress), tr(STR_POCKET_IN_PROGRESS_FORMAT),
                        static_cast<unsigned>(readingProgressPercent[index]));
          state = progress;
        }
        return item->byline[0] == '\0' ? state : std::string(item->byline) + " · " + state;
      });
}

void PocketActivity::render(RenderLock&&) {
  if (entry == Entry::RefreshHome) {
    renderRefreshStrip();
    initialRenderComplete = true;
    return;
  }
  renderer.clearScreen();

  const auto& metrics = UITheme::getInstance().getMetrics();
  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();

  int viewableTop = 0;
  int viewableRight = 0;
  int viewableBottom = 0;
  int viewableLeft = 0;
  renderer.getOrientedViewableTRBL(&viewableTop, &viewableRight, &viewableBottom, &viewableLeft);

  const Rect hintSafeArea = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int safeLeft = std::max(viewableLeft, hintSafeArea.x);
  const int safeTop = std::max(viewableTop, hintSafeArea.y);
  const int safeRight = std::min(screenWidth - viewableRight, hintSafeArea.x + hintSafeArea.width);
  const int safeBottom = std::min(screenHeight - viewableBottom, hintSafeArea.y + hintSafeArea.height);

  const int headerY = std::max(safeTop, metrics.topPadding);
  const int headerWidth = std::max(0, safeRight - safeLeft);
  char freshness[80];
  if (view == View::ReadingList)
    formatReadingFreshness(freshness, sizeof(freshness));
  else
    formatFreshness(freshness, sizeof(freshness));
  const char* title = headerLabel();
  if (syncNotice == SyncNotice::None) {
    if (view == View::Today)
      title = tr(STR_POCKET_TODAY);
    else if (view == View::Sections)
      title = tr(STR_POCKET_LISTS);
    else if (view == View::ReadingList)
      title = tr(STR_POCKET_READING);
    else {
      const auto* section = selectedSection();
      if (section != nullptr) title = sectionLabel(*section);
    }
  }
  if (headerWidth > 0 && metrics.headerHeight > 0) {
    GUI.drawHeader(renderer, Rect{safeLeft, headerY, headerWidth, metrics.headerHeight}, title,
                   view == View::Today || view == View::ReadingList ? freshness : nullptr);
  }

  const int sideInset = std::max(metrics.contentSidePadding, metrics.sideButtonHintsWidth + metrics.verticalSpacing);
  const int contentY = headerY + metrics.headerHeight + metrics.verticalSpacing;
  const Rect content{safeLeft + sideInset, contentY, std::max(0, safeRight - safeLeft - sideInset * 2),
                     std::max(0, safeBottom - contentY - metrics.verticalSpacing)};
  if (syncNotice == SyncNotice::Updating || syncNotice == SyncNotice::Downloading) {
    UITheme::drawCenteredText(
        renderer, content, UI_10_FONT_ID, content.y + content.height / 2,
        syncNotice == SyncNotice::Downloading ? tr(STR_POCKET_DOWNLOADING) : tr(STR_POCKET_SYNCING), true);
  } else if (view == View::Today)
    renderToday(content);
  else if (view == View::Sections)
    renderSections(content);
  else if (view == View::ReadingList)
    renderReadings(content);
  else if (view == View::Section)
    renderSection(content);
  else
    renderDetail(content);

  const auto* section = selectedSection();
  const size_t selection = view == View::Today         ? todaySelection
                           : view == View::Sections    ? sectionIndex
                           : view == View::ReadingList ? readingIndex
                                                       : itemIndex;
  const size_t selectionCount = view == View::Today         ? todayItemCount()
                                : view == View::Sections    ? snapshot.sectionCount + 1
                                : view == View::ReadingList ? readings.itemCount
                                : section == nullptr        ? 0
                                                            : section->itemCount;
  const bool canOpen = view == View::Today         ? canOpenTodaySelection()
                       : view == View::Sections    ? sectionIndex <= snapshot.sectionCount
                       : view == View::ReadingList ? readings.itemAt(readingIndex) != nullptr
                       : view == View::Section     ? selectedItem() != nullptr
                                                   : false;
  const char* previousLabel = !workerRunning && view != View::Detail && selection > 0 ? tr(STR_POCKET_PREVIOUS) : "";
  const char* nextLabel =
      !workerRunning && view != View::Detail && selection + 1 < selectionCount ? tr(STR_POCKET_NEXT) : "";
  const char* confirmLabel = "";
  if (!workerRunning) {
    if (view == View::ReadingList && canOpen) {
      confirmLabel = selectedReadingDownloaded() ? tr(STR_OPEN)
                     : canSync()                 ? tr(STR_POCKET_DOWNLOAD)
                                                 : tr(STR_POCKET_HARI);
    } else {
      confirmLabel = !canSync() ? tr(STR_POCKET_HARI) : canOpen ? tr(STR_OPEN) : "";
    }
  }
  const char* todayLabel = workerRunning ? "" : view == View::Today ? tr(STR_POCKET_LISTS) : tr(STR_POCKET_TODAY);
  const char* syncLabel = workerRunning ? "" : canSync() ? tr(STR_POCKET_SYNC) : tr(STR_POCKET_HARI);
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), confirmLabel, todayLabel, syncLabel);
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  GUI.drawSideButtonHints(renderer, previousLabel, nextLabel);

  renderer.displayBuffer();
  initialRenderComplete = true;
}
