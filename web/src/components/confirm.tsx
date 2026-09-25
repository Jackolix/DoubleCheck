import { useState, type ReactNode } from "react"

import {
  AlertDialog,
  AlertDialogAction,
  AlertDialogCancel,
  AlertDialogContent,
  AlertDialogDescription,
  AlertDialogFooter,
  AlertDialogHeader,
  AlertDialogTitle,
} from "@/components/ui/alert-dialog"
import { buttonVariants } from "@/components/ui/button"
import { Input } from "@/components/ui/input"

interface ConfirmOptions {
  title: string
  body: ReactNode
  action: string
  destructive?: boolean
  /** Require typing this text before the action is enabled. */
  typeToConfirm?: string
}

/** Returns [ask, dialog]: render `dialog`, call `ask(options)` to get a boolean. */
export function useConfirm(): [(o: ConfirmOptions) => Promise<boolean>, ReactNode] {
  const [state, setState] = useState<(ConfirmOptions & { resolve: (v: boolean) => void }) | null>(null)
  const [typed, setTyped] = useState("")

  const ask = (o: ConfirmOptions) =>
    new Promise<boolean>((resolve) => {
      setTyped("")
      setState({ ...o, resolve })
    })

  const close = (v: boolean) => {
    state?.resolve(v)
    setState(null)
  }

  const blocked = !!state?.typeToConfirm && typed !== state.typeToConfirm
  const dialog = (
    <AlertDialog open={!!state} onOpenChange={(open) => !open && close(false)}>
      <AlertDialogContent>
        <AlertDialogHeader>
          <AlertDialogTitle>{state?.title}</AlertDialogTitle>
          <AlertDialogDescription asChild>
            <div className="space-y-2">{state?.body}</div>
          </AlertDialogDescription>
        </AlertDialogHeader>
        {state?.typeToConfirm && (
          <div className="space-y-1.5">
            <label className="text-sm" htmlFor="confirm-type">
              Type <span className="font-mono font-semibold">{state.typeToConfirm}</span> to confirm
            </label>
            <Input id="confirm-type" value={typed} onChange={(e) => setTyped(e.target.value)} autoComplete="off" />
          </div>
        )}
        <AlertDialogFooter>
          <AlertDialogCancel onClick={() => close(false)}>Cancel</AlertDialogCancel>
          <AlertDialogAction
            disabled={blocked}
            className={state?.destructive ? buttonVariants({ variant: "destructive" }) : undefined}
            onClick={() => close(true)}
          >
            {state?.action}
          </AlertDialogAction>
        </AlertDialogFooter>
      </AlertDialogContent>
    </AlertDialog>
  )
  return [ask, dialog]
}
