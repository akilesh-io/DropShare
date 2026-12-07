// Toast notifications.
//
//   toast("Link copied", { type: "success" })
//   toast("Couldn't upload photo.jpg", { type: "error", actions: [{ label: "Retry", onClick: retry }] })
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

export function toast(title, { type = "info", duration = DURATIONS[type], actions = [] } = {}) {
  const el = document.createElement("div")
  el.className = "toast"
  el.dataset.type = type
  el.setAttribute("role", type === "error" ? "alert" : "status")
  el.innerHTML = `
    <svg class="toast-icon" viewBox="0 0 24 24" aria-hidden="true">${ICONS[type]}</svg>
    <div class="toast-body"><p class="toast-title"></p></div>
    <button type="button" class="toast-close" aria-label="Close">
      <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M18 6L6 18M6 6l12 12"/></svg>
    </button>`
  el.querySelector(".toast-title").textContent = title

  const dismiss = () => {
    el.classList.add("toast-leaving")
    setTimeout(() => el.remove(), 200)
  }

  if (actions.length) {
    const row = document.createElement("div")
    row.className = "toast-actions"
    for (const { label, onClick } of actions) {
      const button = document.createElement("button")
      button.type = "button"
      button.className = "toast-action"
      button.textContent = label
      button.onclick = () => { onClick(); dismiss() }
      row.append(button)
    }
    el.querySelector(".toast-body").append(row)
  }

  // Closes after `duration`, but not while the pointer is on it.
  let timer
  const start = () => { if (duration) timer = setTimeout(dismiss, duration) }
  el.onmouseenter = () => clearTimeout(timer)
  el.onmouseleave = start
  el.querySelector(".toast-close").onclick = dismiss
  start()

  const region = toastRegion()
  region.append(el)
  while (region.children.length > MAX_TOASTS) region.firstElementChild.remove()

  return { dismiss }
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
