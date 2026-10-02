import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { Search } from "lucide-react"
import { useEffect, useState } from "react"
import { useNavigate } from "react-router"
import { toast } from "sonner"

import { api, call, errorMessage, type User, type UserDetail } from "@/api/client"
import { Button } from "@/components/ui/button"
import { Checkbox } from "@/components/ui/checkbox"
import { Dialog, DialogContent, DialogDescription, DialogFooter, DialogHeader, DialogTitle } from "@/components/ui/dialog"
import { Input } from "@/components/ui/input"
import { plural, userKey } from "@/lib/format"
import { cn } from "@/lib/utils"

/** Gives the second factors of `from` to another user, for recreated accounts. */
export function MoveMethodsDialog({ from, open, onOpenChange }: { from: UserDetail; open: boolean; onOpenChange: (o: boolean) => void }) {
  const qc = useQueryClient()
  const navigate = useNavigate()
  const [q, setQ] = useState("")
  const [dq, setDq] = useState("")
  const [target, setTarget] = useState<User | null>(null)
  const [removeOld, setRemoveOld] = useState(false)
  const key = userKey(from)

  useEffect(() => {
    const t = setTimeout(() => setDq(q.trim()), 250)
    return () => clearTimeout(t)
  }, [q])
  useEffect(() => {
    if (open) {
      setQ(from.username)
      setTarget(null)
      setRemoveOld(false)
    }
  }, [open, from.username])

  const found = useQuery({
    queryKey: ["users", { q: dq, page_size: 8 }],
    queryFn: () => call(api.GET("/users", { params: { query: { q: dq, page_size: 8 } } })),
    enabled: open && dq.length > 0,
  })
  const users = (found.data?.items ?? []).filter((u) => u.id !== from.id)

  const move = useMutation({
    mutationFn: async (to: User) => {
      await call(api.POST("/users/{userId}/move-methods", { params: { path: { userId: from.id } }, body: { target_user_id: to.id } }))
      if (removeOld) await call(api.DELETE("/users/{userId}", { params: { path: { userId: from.id } } }))
      return to
    },
    onSuccess: (to) => {
      qc.invalidateQueries({ queryKey: ["user"] })
      qc.invalidateQueries({ queryKey: ["users"] })
      qc.invalidateQueries({ queryKey: ["audit"] })
      toast.success(`${userKey(to)} now signs in with the second factors of ${key}`)
      onOpenChange(false)
      navigate(`/users/${to.id}`)
    },
    onError: (e) => {
      qc.invalidateQueries({ queryKey: ["user"] })
      toast.error(errorMessage(e))
    },
  })

  // YubiKeys keep time- and counter-based codes under the account's name.
  const keyNamed = from.methods.some((m) => m.type === "yubikey_totp" || m.type === "yubikey_hotp")
  const renamed = target && userKey(target).toLowerCase() !== key.toLowerCase()

  return (
    <Dialog open={open} onOpenChange={onOpenChange}>
      <DialogContent>
        <DialogHeader>
          <DialogTitle>Move second factors of {key}</DialogTitle>
          <DialogDescription>
            For an account that was recreated or replaced: the other user signs in with the same authenticator app or YubiKey and does
            not enroll again. Offline sign-in is set up again at their next online sign-in.
          </DialogDescription>
        </DialogHeader>

        <div className="space-y-3">
          <div className="relative">
            <Search className="pointer-events-none absolute top-1/2 left-2.5 size-4 -translate-y-1/2 text-muted-foreground" />
            <Input
              className="pl-8"
              placeholder="Search the user to move them to"
              value={q}
              onChange={(e) => {
                setQ(e.target.value)
                setTarget(null)
              }}
              aria-label="Search the user to move the second factors to"
              autoFocus
            />
          </div>
          <div role="radiogroup" aria-label="Users" className="max-h-64 space-y-1 overflow-y-auto">
            {users.map((u) => (
              <button
                key={u.id}
                type="button"
                role="radio"
                aria-checked={target?.id === u.id}
                onClick={() => setTarget(u)}
                className={cn(
                  "flex w-full items-start justify-between gap-3 rounded-md border px-3 py-2 text-left hover:bg-muted",
                  target?.id === u.id && "border-primary bg-muted",
                )}
              >
                <span className="min-w-0">
                  <span className="font-medium">{userKey(u)}</span>
                  {u.display_name && <span className="ml-2 text-muted-foreground">{u.display_name}</span>}
                  {/* Two accounts can share a name; the SID tells them apart. */}
                  {(u.sid || u.entra_sid) && <span className="block font-mono text-xs break-all text-muted-foreground">{u.sid || u.entra_sid}</span>}
                </span>
                <span className="shrink-0 text-xs text-muted-foreground">
                  {u.method_count > 0 ? plural(u.method_count, "second factor") : "Not enrolled"}
                </span>
              </button>
            ))}
            {dq && !found.isPending && users.length === 0 && (
              <p className="py-2 text-muted-foreground">
                No other user matches. The new account appears here after its first sign-in, after a directory sync, or when you add it
                by hand.
              </p>
            )}
          </div>

          {target && target.method_count > 0 && (
            <p className="text-muted-foreground">
              {userKey(target)} keeps the second factors it already has; its primary one stays primary.
            </p>
          )}
          {target && keyNamed && renamed && (
            <p className="rounded-md border border-locked/30 bg-locked-soft px-3 py-2">
              A YubiKey stores its time- and counter-based codes under the account name {key}. Under another name the sign-in screen does
              not find them; enroll the YubiKey again for {userKey(target)}.
            </p>
          )}
          <label className="flex items-start gap-2">
            <Checkbox checked={removeOld} onCheckedChange={(v) => setRemoveOld(v === true)} className="mt-0.5" />
            <span>
              Delete {key} afterwards
              <span className="block text-xs text-muted-foreground">It has no second factor left. Its activity stays in the log.</span>
            </span>
          </label>
        </div>

        <DialogFooter>
          <Button variant="outline" onClick={() => onOpenChange(false)}>
            Cancel
          </Button>
          <Button disabled={!target || move.isPending} onClick={() => target && move.mutate(target)}>
            Move second factors
          </Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  )
}
