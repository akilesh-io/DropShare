// Progress toast for large downloads.
//
// Files over LARGE are streamed straight to disk through the browser's save dialog
// (File System Access API: Chrome and Edge), so the toast can show how far along they are.
// Small files, and browsers without the API, keep the browser's own download.

import { toast } from "components/toast"

const LARGE = 50 * 1024 * 1024

document.addEventListener("click", async (e) => {
  const link = e.target.closest('a[href^="/f/"], a[href^="/d/"]')
  if (!link || !window.showSaveFilePicker || e.button !== 0 || e.ctrlKey || e.metaKey || e.shiftKey) return

  const { name, size } = describe(link)
  if (!(size > LARGE)) return

  e.preventDefault()
  let handle
  try {
    handle = await showSaveFilePicker({ suggestedName: name })
  } catch {
    return // save dialog closed
  }
  download(link.href, handle, name)
})

// Sizes come from the file cards: data-byte-size on each .file.
function describe(link) {
  const sizeOf = (el) => Number(el.dataset.byteSize) || 0

  if (link.pathname.startsWith("/d/")) {
    const files = link.closest(".folder")?.querySelectorAll(".file[data-byte-size]") || []
    return { name: "DropShare.zip", size: [...files].reduce((sum, el) => sum + sizeOf(el), 0) }
  }

  const file = link.closest(".file")
  return { name: file?.dataset.filename, size: file ? sizeOf(file) : 0 }
}

async function download(url, handle, name) {
  const controller = new AbortController()
  const t = toast(`Downloading ${name}`, {
    duration: 0,
    progress: null,
    actions: [{ label: "Cancel", onClick: () => controller.abort() }]
  })

  try {
    const res = await fetch(url, { signal: controller.signal })
    if (!res.ok) throw new Error(`HTTP ${res.status}`)

    // The folder ZIP is streamed, which drops Content-Length, so it sends its size separately.
    const total = Number(res.headers.get("Content-Length") || res.headers.get("X-Archive-Size"))
    let loaded = 0
    const countBytes = new TransformStream({
      transform(chunk, stream) {
        loaded += chunk.length
        if (total) t.progress(loaded / total)
        stream.enqueue(chunk)
      }
    })

    await res.body.pipeThrough(countBytes).pipeTo(await handle.createWritable(), { signal: controller.signal })
    t.update(`Downloaded ${name}`, { type: "success" })
  } catch (error) {
    if (controller.signal.aborted) return t.dismiss()
    console.error("Download failed", url, error)
    t.update(`Couldn't download ${name}`, { type: "error", duration: 0 })
  }
}
