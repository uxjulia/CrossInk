#pragma once
#include <GfxRenderer.h>
#include <Logging.h>
#include <Memory.h>

namespace ReaderUtils {
// Lazy PSRAM storage, reused for page turns and released with its reader.
struct DeferredGrayscalePlanes {
  HeapByteBuffer lsb;
  HeapByteBuffer msb;
  size_t bytes = 0;
};

// Two whole AA planes in PSRAM: render each plane once, either during a base
// refresh or before a combined presentation. False without room for both.
inline bool allocateDeferredGrayscalePlanes(const GfxRenderer& renderer, DeferredGrayscalePlanes& planes) {
  if (!psramHeapAvailable()) return false;
  constexpr size_t PSRAM_PLANE_RESERVE = 128 * 1024;
  const size_t planeBytes = static_cast<size_t>(renderer.getDisplayWidthBytes()) * renderer.getDisplayHeight();
  if (planes.bytes == planeBytes && planes.lsb && planes.msb) return true;
  planes = {};
  auto& lsb = planes.lsb;
  auto& msb = planes.msb;
  const auto psram = byteHeapSnapshot(MemoryPool::Psram);
  if (psram.free < 2 * planeBytes + PSRAM_PLANE_RESERVE || psram.largest < planeBytes) return false;
  lsb = makePsramByteBufferNoThrow(planeBytes);
  if (lsb) msb = makePsramByteBufferNoThrow(planeBytes);
  if (!lsb || !msb) {
    LOG_ERR("READER", "Deferred grayscale allocation failed; using blocking pass");
    lsb.reset();
    msb.reset();
    return false;
  }
  planes.bytes = planeBytes;
  return true;
}

// Separate-base drivers refresh BW while both AA planes render into PSRAM.
// Combined drivers stage BW and AA before presenting once. Reuse these full
// planes there too, avoiding repeated text traversal for each 80-row strip.
// The framebuffer stays untouched, so no BW snapshot/restore. renderPlane()
// draws one plane (clearScreen(0x00) already done, render mode set) and
// returns false on failure, which drops the gray pass. Returns false, with
// nothing displayed, on ordinary cleanup turns or when the panel/PSRAM cannot use this path:
// the caller takes its blocking path.
template <typename PlaneFn>
bool displayDeferredGrayscale(GfxRenderer& renderer, int& pagesUntilFullRefresh, DeferredGrayscalePlanes& planes,
                              PlaneFn&& renderPlane, [[maybe_unused]] const bool pairTextPlanes = false,
                              const bool textPlanesPrepared = false, void (*present)(void*) = nullptr,
                              void* presentContext = nullptr, int entryRefreshFrequency = 0) {
  const bool combined = renderer.combinesGrayscaleBase();
  // Combined panels can keep their normal entry scrub and use the same paired
  // text masks as page turns. Separate panels need their own preconditioning.
  const bool cleanEntry = combined && pagesUntilFullRefresh == 0 && entryRefreshFrequency > 0;
  if (pagesUntilFullRefresh <= 1 && !cleanEntry) return false;
  if (!combined && !renderer.supportsDeferredGrayscaleBase()) return false;
  if (cleanEntry) {
    // The first AA pass can still allocate up to eight driver planes (EEGO
    // base, two masks, three Gray3 and two light-tone buffers). Leave room
    // for those plus our pair, even when PSRAM is fragmented.
    const size_t bytes = static_cast<size_t>(renderer.getDisplayWidthBytes()) * renderer.getDisplayHeight();
    if (byteHeapSnapshot(MemoryPool::Psram).largest < 10 * bytes + 128 * 1024) return false;
  }
  if (!allocateDeferredGrayscalePlanes(renderer, planes)) return false;
  auto& lsb = planes.lsb;
  auto& msb = planes.msb;
  if (combined) {
    LOG_DBG("READER", "Combined grayscale: preparing full-page planes");
    renderer.displayGrayscaleBase(cleanEntry ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);
  } else {
    LOG_DBG("READER", "Deferred grayscale: preparing planes during base refresh");
    renderer.displayGrayscaleBaseAsync(HalDisplay::FAST_REFRESH);
  }
  pagesUntilFullRefresh = cleanEntry ? entryRefreshFrequency : pagesUntilFullRefresh - 1;
  bool ok = true;
#if defined(BOARD_HAS_PSRAM) || (defined(FREEINK_FB_PSRAM) && FREEINK_FB_PSRAM) || defined(CROSSINK_MEMORY_TEST)
  if (pairTextPlanes && !renderer.grayPlanesAreAbsolute()) {
    renderer.setRenderMode(GfxRenderer::GRAYSCALE_LSB);
    renderer.beginGrayPairTarget(lsb.get(), msb.get());
    if (!textPlanesPrepared) renderer.clearScreen(0x00);
    ok = renderPlane();
    renderer.endStripTarget();
  } else
#endif
  {
    for (const auto mode : {GfxRenderer::GRAYSCALE_LSB, GfxRenderer::GRAYSCALE_MSB}) {
      if (!ok) break;
      renderer.setRenderMode(mode);
      renderer.beginStripTarget(mode == GfxRenderer::GRAYSCALE_LSB ? lsb.get() : msb.get(), 0,
                                renderer.getDisplayHeight());
      if (!textPlanesPrepared) renderer.clearScreen(0x00);
      ok = renderPlane();
      renderer.endStripTarget();
    }
  }
  renderer.setRenderMode(GfxRenderer::BW);
  if (!combined) renderer.waitRefreshComplete();
  if (ok) {
    renderer.copyGrayscalePlanes(lsb.get(), msb.get());
    if (present)
      present(presentContext);
    else
      renderer.displayGrayBuffer();
  }
  renderer.cleanupGrayscaleWithFrameBuffer();
  return true;
}

}  // namespace ReaderUtils
