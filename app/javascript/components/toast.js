// Toast notifications.
//
//   toast("Link copied", { type: "success" })
//   toast("Couldn't upload photo.jpg", { type: "error", actions: [{ label: "Retry", onClick: retry }] })
//
//   const t = toast("Downloading photo.jpg", { duration: 0, progress: 0 })
//   t.progress(0.4)                                   // fills the bar; null makes it indeterminate
//   t.update("Downloaded photo.jpg", { type: "success" })
//
// type: info | success | warning | error. duration: 0 keeps it until closed.
// Server flash messages, rendered by the layout as <div data-toast="notice|alert">, show on load.

const DURATIONS = { info: 4000, success: 3000, warning: 8000, error: 8000 }
const MAX_TOASTS = 4

const ICONS = {
  info: `<path d="M12 11v6M12 7.5h0"/>`,
  success: `<path d="M7.5 12.5l3 3 6-6.5"/>`,
  warning: `<path d="M12 7v6M12 16.5h0"/>`,
  error: `<path d="M8.5 8.5l7 7M15.5 8.5l-7 7"/>`
}

export function toast(title, options = {}) {
  const el = document.createElement("div")
  el.className = "toast"
  el.innerHTML = `
    <svg class="toast-icon" viewBox="0 0 24 24" aria-hidden="true"></svg>
    <div class="toast-body">
      <p class="toast-title"></p>
      <div class="toast-bar" hidden><span></span></div>
      <div class="toast-actions"></div>
    </div>
    <button type="button" class="toast-close" aria-label="Close">
      <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M18 6L6 18M6 6l12 12"/></svg>
    </button>`

  let timer
  let duration

  const dismiss = () => {
    clearTimeout(timer)
    el.classList.add("toast-leaving")
    setTimeout(() => el.remove(), 200)
  }

  // Closes after `duration`, but not while the pointer is on it.
  const start = () => {
    clearTimeout(timer)
    if (duration) timer = setTimeout(dismiss, duration)
  }

  // A fraction from 0 to 1 fills the bar; null shows it busy without a value.
  const progress = (value) => {
    const bar = el.querySelector(".toast-bar")
    bar.hidden = false
    bar.classList.toggle("toast-bar-busy", value === null)
    bar.firstElementChild.style.width = value === null ? "" : `${Math.round(value * 100)}%`
  }

  const update = (newTitle, { type = "info", duration: ms = DURATIONS[type], actions = [], progress: value } = {}) => {
    el.dataset.type = type
    el.setAttribute("role", type === "error" ? "alert" : "status")
    el.querySelector(".toast-icon").innerHTML = ICONS[type]
    el.querySelector(".toast-title").textContent = newTitle

    el.querySelector(".toast-bar").hidden = true
    if (value !== undefined) progress(value)

    el.querySelector(".toast-actions").replaceChildren(...actions.map(({ label, onClick }) => {
      const button = document.createElement("button")
      button.type = "button"
      button.className = "toast-action"
      button.textContent = label
      button.onclick = () => { onClick(); dismiss() }
      return button
    }))

    duration = ms
    start()
  }

  el.onmouseenter = () => clearTimeout(timer)
  el.onmouseleave = start
  el.querySelector(".toast-close").onclick = dismiss
  update(title, options)

  const region = toastRegion()
  region.append(el)
  while (region.children.length > MAX_TOASTS) region.firstElementChild.remove()

  return { dismiss, update, progress }
}

function toastRegion() {
  let region = document.querySelector(".toast-region")
  if (!region) {
    region = document.createElement("section")
    region.className = "toast-region"
    region.setAttribute("aria-label", "Notifications")
    document.body.append(region)
  }
  return region
}

// Module scripts run after the page is parsed, so the flash elements are already there.
document.querySelectorAll("[data-toast]").forEach(el => {
  toast(el.textContent.trim(), { type: el.dataset.toast === "alert" ? "error" : "success" })
  el.remove()
})
