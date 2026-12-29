import { TusUpload } from "components/tus_upload"
import { toast } from "components/toast"

const dz = document.querySelector("[data-dropzone]")
const mainInput = document.getElementById("koppu")

if (mainInput) mainInput.multiple = true

let currentDragFolder = null

if (dz && mainInput) {
  dz.addEventListener("click", () => mainInput.click())
  dz.addEventListener("dragover", (e) => e.preventDefault())
  dz.addEventListener("drop", (e) => {
    e.preventDefault()
    createFolder(e.dataTransfer.files)
  })
  mainInput.addEventListener('change', () => {
    const files = Array.from(mainInput.files)
    mainInput.value = null
    createFolder(files)
  })
}

// folder-level drag/drop support
document.addEventListener("dragover", (event) => {
  const folder = event.target.closest('.folder')
  if (folder) {
    event.preventDefault()
    folder.classList.add('folder-drag-over')
    currentDragFolder = folder
  }
})

document.addEventListener('dragenter', (event) => {
  const folder = event.target.closest('.folder')
  if (!folder) return
  if (currentDragFolder && currentDragFolder !== folder) {
    currentDragFolder.classList.remove('folder-drag-over')
  }
  currentDragFolder = folder
  folder.classList.add('folder-drag-over')
})

document.addEventListener('dragleave', (event) => {
  const folder = event.target.closest('.folder')
  if (!folder) return
  const related = event.relatedTarget
  if (related && folder.contains(related)) return
  folder.classList.remove('folder-drag-over')
  if (currentDragFolder === folder) currentDragFolder = null
})

document.addEventListener("drop", (event) => {
  const folder = event.target.closest('.folder')
  if (!folder) return

  event.preventDefault()
  event.stopPropagation()
  folder.classList.remove('folder-drag-over')
  currentDragFolder = null

  const files = event.dataTransfer.files
  const koppuraiId = folder.dataset.folderId
  const token = document.querySelector('meta[name="csrf-token"]').content
  if (!files || !files.length || !koppuraiId) return

  uploadFilesInBatches(files, koppuraiId, token).catch(err => console.error('One or more uploads failed', err))
})

// prevent browser opening file on any drag/drop outside targets
;["dragenter", "dragover", "dragleave", "drop"].forEach(event => {
  document.addEventListener(event, (e) => e.preventDefault())
})

// PASTE TO UPLOAD
document.addEventListener("paste", (event) => {
  if (event.target.closest?.("input, textarea, [contenteditable]")) return

  const files = clipboardFiles(event.clipboardData)
  if (!files.length) {
    const textFile = clipboardTextFile(event.clipboardData)
    if (textFile) files.push(textFile)
  }
  if (!files.length) return

  event.preventDefault()
  createFolder(files)
})

function clipboardFiles(clipboardData) {
  if (!clipboardData) return []

  const files = [
    ...Array.from(clipboardData.files || []),
    ...Array.from(clipboardData.items || [])
      .filter(item => item.kind === "file")
      .map(item => item.getAsFile())
      .filter(Boolean)
  ]

  const unique = new Map(files.map(file => [`${file.name}:${file.size}:${file.lastModified}`, file]))
  return [...unique.values()]
}

function clipboardTextFile(clipboardData) {
  const text = clipboardData?.getData("text/plain")
  if (!text?.trim()) return null

  return new File([text], "pasted-text.txt", { type: "text/plain" })
}

// Click handler for per-folder add buttons
document.addEventListener('click', (e) => {
  const btn = e.target.closest('.add-file-btn')
  if (!btn) return
  const id = btn.dataset.koppuraiId
  const fileInput = document.getElementById(`koppu-input-${id}`)
  if (fileInput) fileInput.click()
})

// Handle per-folder file input changes
document.addEventListener('change', (e) => {
  const el = e.target
  if (!el.classList || !el.classList.contains('koppu-input')) return
  const files = el.files
  const koppuraiId = el.dataset.koppuraiId
  if (!files || !files.length) return
  const token = document.querySelector('meta[name="csrf-token"]').content
  uploadFilesInBatches(files, koppuraiId, token).catch(err => console.error('One or more uploads failed', err))
  el.value = null
})

function ensureDrawer() {
  let drawer = document.getElementById('drawer-folders')
  if (drawer) return drawer

  drawer = document.createElement('aside')
  drawer.className = 'drawer'
  drawer.id = 'drawer-folders'
  drawer.innerHTML = '<h3 class="heading-xs">Share Files</h3>'

  const statsEl = document.querySelector('.stats')
  if (statsEl) {
    statsEl.replaceWith(drawer)
  } else {
    document.querySelector('.main').insertAdjacentElement('afterend', drawer)
  }

  return drawer
}

async function createFolder(files){
  const token = document.querySelector('meta[name="csrf-token"]').content

  // create new folder on server and receive rendered folder HTML
  const res = await fetch('/drop/new', {
    method: 'POST',
    headers: { 'Accept': 'text/html', 'X-CSRF-Token': token }
  })
  if (!res.ok) {
    console.error('Failed to create folder', res.status)
    toast("Couldn't create a folder. Check your connection.", { type: 'error' })
    return
  }
  const html = await res.text()
  if (!html || !html.trim()) {
    console.error('Empty folder HTML from server')
    toast("Couldn't create a folder. Check your connection.", { type: 'error' })
    return
  }

  // parse and insert the new folder element
  const temp = document.createElement('div')
  temp.innerHTML = html
  const folderEl = temp.firstElementChild
  const drawer = ensureDrawer()
  if (drawer && folderEl) {
    const existingFolder = drawer.querySelector('.folder')
    if (existingFolder) {
      drawer.insertBefore(folderEl, existingFolder)
    } else {
      drawer.appendChild(folderEl)
    }
  }

  const koppuraiId = folderEl && folderEl.dataset && folderEl.dataset.folderId
  if (!koppuraiId) {
    console.error('Could not determine new koppurai id')
    return
  }

  try {
    await uploadFilesInBatches(files, koppuraiId, token)
  } catch (err) {
    console.error('One or more uploads failed', err)
  }
}

const MAX_CONCURRENT_UPLOADS = 6

async function uploadFilesInBatches(files, koppuraiId, token, { checkDuplicates = true, limit = MAX_CONCURRENT_UPLOADS } = {}) {
  let queue = Array.from(files)
  const failures = []

  if (checkDuplicates) {
    const duplicates = findDuplicates(queue, koppuraiId)
    if (duplicates.size) {
      queue = queue.filter(file => !duplicates.has(file))
      warnDuplicates([...duplicates], koppuraiId, token)
    }
  }

  const total = queue.length

  async function worker() {
    let file
    while ((file = queue.shift())) {
      try {
        await uploadFile(file, koppuraiId, token)
      } catch (error) {
        failures.push(error)
      }
    }
  }

  await Promise.all(Array.from({ length: Math.min(limit, queue.length) }, worker))

  const uploaded = total - failures.length
  if (uploaded) toastUploaded(uploaded, koppuraiId)
  if (failures.length) throw failures[0]
}

// One toast per batch, with the folder's share link.
function toastUploaded(count, koppuraiId) {
  const link = document.querySelector(`.folder[data-folder-id="${koppuraiId}"] .copy-btn`)?.dataset.link
  const title = count === 1 ? 'File uploaded' : `${count} files uploaded`
  if (!link) return toast(title, { type: 'success' })

  const action = navigator.share
    ? { label: 'Share', onClick: () => navigator.share({ url: link }).catch(() => {}) }
    : { label: 'Copy link', onClick: () => navigator.clipboard.writeText(link).then(() => toast('Link copied', { type: 'success' })) }

  toast(title, { type: 'success', duration: 8000, actions: [action] })
}

// DUPLICATE WARNING
// A file counts as a duplicate when one with the same name and size is already in the
// folder, is uploading to it now, or comes earlier in the same selection. Duplicates are
// held back while the rest upload, and a toast offers to upload them anyway.
function findDuplicates(files, koppuraiId) {
  const fileKey = (name, size) => `${name}\u0000${size}`
  const target = document.getElementById(`folder-${koppuraiId}-files`)

  const present = new Set(
    Array.from(target?.querySelectorAll('.file') || [])
      .filter(el => el.dataset.filename && el.dataset.uploadState !== 'error')
      .map(el => fileKey(el.dataset.filename, el.dataset.byteSize))
  )

  const duplicates = new Set()
  for (const file of files) {
    const key = fileKey(file.name, file.size)
    if (present.has(key)) duplicates.add(file)
    present.add(key)
  }

  return duplicates
}

function warnDuplicates(duplicates, koppuraiId, token) {
  const title = duplicates.length === 1
    ? `Skipped ${duplicates[0].name}: already in this folder`
    : `Skipped ${duplicates.length} files already in this folder`

  toast(title, {
    type: 'warning',
    duration: 10000,
    actions: [{
      label: 'Upload anyway',
      onClick: () => uploadFilesInBatches(duplicates, koppuraiId, token, { checkDuplicates: false })
        .catch(err => console.error('One or more uploads failed', err))
    }]
  })
}

// UPLOAD PROGRESS CARD
const RING = 2 * Math.PI * 48
const RING_LABELS = { processing: 'Saving', retrying: 'Retrying', error: 'Failed' }

function humanFileSize(bytes) {
  if (!Number.isFinite(bytes)) return ""

  const units = ["Bytes", "KB", "MB", "GB", "TB"]
  let size = bytes, unit = 0
  while (size >= 1024 && unit < units.length - 1) { size /= 1024; unit += 1 }

  return `${unit === 0 ? size : size.toFixed(1)} ${units[unit]}`
}

function createUploadCard(file, koppuraiId) {
  const target = document.getElementById(`folder-${koppuraiId}-files`)
  if (!target) return null

  const card = document.createElement('div')
  card.className = 'file file-uploading'
  card.title = file.name
  card.dataset.filename = file.name
  card.dataset.byteSize = file.size
  card.innerHTML = `
    <div class="file-preview">
      <div class="upload-progress">
        <svg class="progress-ring" viewBox="0 0 120 120" aria-hidden="true">
          <circle class="progress-ring-bg" cx="60" cy="60" r="48"></circle>
          <circle class="progress-ring-bar" cx="60" cy="60" r="48"></circle>
        </svg>
        <span class="progress-label" role="progressbar" aria-valuemin="0" aria-valuemax="100"></span>
      </div>
    </div>
    <div class="file-meta"><p class="text-xs"></p><p class="text-xs"></p></div>`

  const [nameEl, sizeEl] = card.querySelectorAll('.file-meta p')
  nameEl.textContent = file.name
  sizeEl.textContent = humanFileSize(file.size)

  target.insertBefore(card, target.querySelector('.add-file-btn')) // null anchor appends
  setCardState(card, 'uploading', 0)
  return card
}

// uploading: arc fills to percent · processing: quarter arc, spun by CSS · error: full red ring
function setCardState(card, state, percent = 100) {
  if (!card) return

  const bar = card.querySelector('.progress-ring-bar')
  const label = card.querySelector('.progress-label')
  const value = Math.round(Math.max(0, Math.min(100, percent)))

  card.dataset.uploadState = state
  bar.style.strokeDasharray = state === 'processing' ? `${RING * 0.25} ${RING}` : RING
  bar.style.strokeDashoffset = state === 'uploading' ? RING * (1 - value / 100) : 0
  label.textContent = RING_LABELS[state] || `${value}%`
  if (state === 'uploading') label.setAttribute('aria-valuenow', value)
}

// UPLOAD FUNCTION
// TusUpload already retries each chunk for about half a minute. When that isn't enough
// (a longer outage, a server restart) the whole upload is retried on this schedule. Each
// retry resumes from the bytes the server holds, so nothing already sent goes again.
const AUTO_RETRY_DELAYS = [5000, 15000, 30000, 60000, 120000]

async function uploadFile(file, koppuraiId, token) {
  const card = createUploadCard(file, koppuraiId)

  const upload = new TusUpload(file, {
    headers: { "X-CSRF-Token": token },
    onProgress: ({ loaded, total }) => setCardState(card, 'uploading', (loaded / total) * 100)
  })

  let signedId = null

  for (let attempt = 0; ; attempt++) {
    try {
      signedId ||= (await upload.start()).signedId

      setCardState(card, 'processing')
      swapCardForFile(card, await attachToFolder(signedId, koppuraiId, token), koppuraiId)

      return { ok: true }
    } catch (error) {
      const delay = AUTO_RETRY_DELAYS[attempt]

      if (delay === undefined || !error.retriable) {
        console.error('Upload failed for', file.name, error)
        setCardState(card, 'error')
        if (card) card.title = `${file.name} — ${error.message}`
        toastUploadFailed(file, error, () => {
          card?.remove()
          uploadFile(file, koppuraiId, token).catch(() => {})
        })
        throw error
      }

      console.warn(`Upload of ${file.name} failed, retrying (${attempt + 1}/${AUTO_RETRY_DELAYS.length})`, error)
      setCardState(card, 'retrying')
      if (card) card.title = `${file.name} — ${error.message}. Retrying…`
      await waitToRetry(delay)
    }
  }
}

// Network and server failures get a Retry button; any other failure says why instead.
function toastUploadFailed(file, error, retry) {
  if (error.retriable) {
    toast(`Couldn't upload ${file.name}`, { type: 'error', duration: 0, actions: [{ label: 'Retry', onClick: retry }] })
  } else {
    toast(`Couldn't upload ${file.name}: ${error.message}`, { type: 'error', duration: 0 })
  }
}

// Waits out the delay, or until the browser is back online if it is offline now. Coming
// back online also cuts the wait short.
function waitToRetry(delay) {
  return new Promise(resolve => {
    const done = () => {
      clearTimeout(timer)
      window.removeEventListener('online', done)
      resolve()
    }

    const timer = navigator.onLine === false ? null : setTimeout(done, delay)
    window.addEventListener('online', done)
  })
}

// Hands the finished blob to the folder, which renders the file back to us.
async function attachToFolder(signedId, koppuraiId, token) {
  let res
  try {
    res = await fetch("/drop", {
      method: "POST",
      headers: { "X-CSRF-Token": token, "Content-Type": "application/json" },
      body: JSON.stringify({ blob_signed_id: signedId, koppurai_id: koppuraiId })
    })
  } catch {
    const error = new Error('Lost the connection while saving the file')
    error.retriable = true
    throw error
  }

  if (!res.ok) {
    const data = await res.json().catch(() => ({}))
    const error = new Error(data.error || `Upload failed (${res.status})`)
    error.retriable = res.status >= 500 || res.status === 408 || res.status === 429
    throw error
  }

  return res.text()
}

// Swap the progress card for the rendered file, keeping its position.
function swapCardForFile(card, html, koppuraiId) {
  const anchor = card && card.isConnected
    ? card
    : document.querySelector(`#folder-${koppuraiId}-files .add-file-btn`)

  if (html.trim() && anchor) anchor.insertAdjacentHTML('beforebegin', html)
  if (card) card.remove()
}

// DELETE CONFIRMATION
document.addEventListener("submit", (e) => {
  const message = e.target.dataset.confirm
  if (message && !window.confirm(message)) e.preventDefault()
})

// COPY BUTTON
document.addEventListener("click", async (e) => {
  const button = e.target.closest(".copy-btn")
  if (!button) return

  await navigator.clipboard.writeText(button.dataset.link)
  const svg = button.querySelector("svg")

  svg.innerHTML = `<path d="M20 6L9 17l-5-5"/>`
  setTimeout(() => {
    svg.innerHTML = `
      <rect x="9" y="9" width="13" height="13" rx="2" ry="2"/>
      <path d="M5 15H4a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v1"/>
    `
  }, 1000)
})


// Scroll link to right
document.querySelectorAll(".share-url").forEach((input) => {
  input.scrollLeft = input.scrollWidth
})



// TODO: call this function when ever components/folder gets init
// Scroll link to right
function scrollInput(){
  document.querySelectorAll(".share-url").forEach((input) => {
    input.scrollLeft = input.scrollWidth
  })
}
