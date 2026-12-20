import { useLayoutEffect, useRef, useState, type ReactNode } from "react"

// Radix returns the focus to a dialog's trigger when the dialog closes. Most
// dialogs here have none: a button or menu item opens them through state. So
// remember what was used last outside dialogs and menus. The focus at the time
// of opening is not enough: the menu item is gone afterwards, and a button that
// is disabled during its request has already lost the focus.
const LAYER = "[role=dialog], [role=alertdialog], [role=menu], [role=listbox]"
const DIALOG = "[role=dialog], [role=alertdialog]"

let lastUsed: HTMLElement | null = null

function remember(e: Event) {
  if (!(e.target instanceof Element) || e.target.closest(LAYER)) return
  // Safari does not focus a button that is clicked, hence the click.
  const control = e.type === "click" ? e.target.closest("button, a[href]") : e.target
  if (control instanceof HTMLElement) lastUsed = control
}
document.addEventListener("focusin", remember, true)
document.addEventListener("click", remember, true)

/** Where the focus can go back to, best first. */
function findOpeners(): HTMLElement[] {
  const active = document.activeElement
  const openers = active instanceof HTMLElement && active.closest(DIALOG) ? [active] : []
  return lastUsed ? [...openers, lastUsed] : openers
}

/** Looks for the opener while rendering, before autoFocus moves the focus. */
function Opener({ onFound }: { onFound: (openers: HTMLElement[]) => void }) {
  const [openers] = useState(findOpeners)
  useLayoutEffect(() => onFound(openers), [openers, onFound])
  return null
}

/**
 * Returns the focus to what opened a dialog. Render `opener` inside the Radix
 * content, which only exists while the dialog is open, and pass it
 * `onCloseAutoFocus`.
 */
export function useReturnFocus(
  onCloseAutoFocus?: (e: Event) => void,
): { opener: ReactNode; onCloseAutoFocus: (e: Event) => void } {
  const openers = useRef<HTMLElement[]>([])
  const [onFound] = useState(() => (found: HTMLElement[]) => {
    openers.current = found
  })
  return {
    opener: <Opener onFound={onFound} />,
    onCloseAutoFocus: (e) => {
      onCloseAutoFocus?.(e)
      if (e.defaultPrevented) return
      const target = openers.current.find((o) => o.isConnected && !o.matches(":disabled"))
      if (!target) return
      e.preventDefault()
      target.focus()
    },
  }
}
