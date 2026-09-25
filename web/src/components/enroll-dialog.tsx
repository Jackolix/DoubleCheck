import { useMutation, useQueryClient } from "@tanstack/react-query"
import { useState } from "react"
import { toast } from "sonner"

import { api, call, errorMessage, type Schemas } from "@/api/client"
import { CopyValue } from "@/components/common"
import { Button } from "@/components/ui/button"
import { Dialog, DialogContent, DialogDescription, DialogFooter, DialogHeader, DialogTitle } from "@/components/ui/dialog"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"
import { RadioGroup, RadioGroupItem } from "@/components/ui/radio-group"
import { methodTypeName } from "@/lib/format"

type OtpType = Schemas["OtpMethodType"]

/** Enrolls an authenticator app or YubiKey OATH credential from the console. */
export function EnrollDialog({ userId, open, onOpenChange }: { userId: string; open: boolean; onOpenChange: (o: boolean) => void }) {
  const qc = useQueryClient()
  const [type, setType] = useState<OtpType>("totp")
  const [name, setName] = useState("")
  const [code, setCode] = useState("")
  const [pending, setPending] = useState<Schemas["PendingOtpMethod"] | null>(null)

  const reset = () => {
    setPending(null)
    setCode("")
    setName("")
    setType("totp")
  }
  const close = (o: boolean) => {
    if (!o) reset()
    onOpenChange(o)
  }

  const start = useMutation({
    mutationFn: () =>
      call(api.POST("/users/{userId}/methods", { params: { path: { userId } }, body: { type, name: name || methodTypeName(type) } })),
    onSuccess: setPending,
    onError: (e) => toast.error(errorMessage(e)),
  })
  const verify = useMutation({
    mutationFn: () =>
      call(
        api.POST("/users/{userId}/methods/{methodId}/verify", {
          params: { path: { userId, methodId: pending!.method.id } },
          body: { code },
        }),
      ),
    onSuccess: (m) => {
      toast.success(`${m.name} is ready`)
      qc.invalidateQueries({ queryKey: ["user", userId] })
      close(false)
    },
    onError: (e) => toast.error(errorMessage(e)),
  })

  return (
    <Dialog open={open} onOpenChange={close}>
      <DialogContent className="sm:max-w-lg">
        <DialogHeader>
          <DialogTitle>{pending ? "Confirm the new second factor" : "Add a second factor"}</DialogTitle>
          <DialogDescription>
            {pending
              ? type === "totp"
                ? "Scan the code with the authenticator app, then enter the 6-digit code it shows."
                : "Add this secret to the YubiKey with YubiKey Manager, then enter the code it produces."
              : "Users can also enroll themselves at their first Windows sign-in."}
          </DialogDescription>
        </DialogHeader>
        {!pending ? (
          <form
            id="enroll-start"
            className="space-y-4"
            onSubmit={(e) => {
              e.preventDefault()
              start.mutate()
            }}
          >
            <RadioGroup value={type} onValueChange={(v) => setType(v as OtpType)} className="gap-2">
              {(["totp", "yubikey_totp", "yubikey_hotp"] as const).map((t) => (
                <label key={t} className="flex items-start gap-3 rounded-md border p-3 has-[:checked]:border-primary">
                  <RadioGroupItem value={t} className="mt-0.5" />
                  <span>
                    {methodTypeName(t)}
                    <span className="block text-xs text-muted-foreground">
                      {t === "totp"
                        ? "Microsoft Authenticator, Google Authenticator and similar apps."
                        : t === "yubikey_totp"
                          ? "A YubiKey OATH credential that changes every 30 seconds."
                          : "A YubiKey OATH credential that changes on each touch."}
                    </span>
                  </span>
                </label>
              ))}
            </RadioGroup>
            <div className="space-y-1.5">
              <Label htmlFor="m-name">Name</Label>
              <Input id="m-name" placeholder={methodTypeName(type)} value={name} onChange={(e) => setName(e.target.value)} />
            </div>
          </form>
        ) : (
          <form
            id="enroll-verify"
            className="space-y-4"
            onSubmit={(e) => {
              e.preventDefault()
              verify.mutate()
            }}
          >
            {pending.qr_code_image && (
              <img src={pending.qr_code_image} alt="QR code for the authenticator app" className="mx-auto size-52 rounded-md bg-white p-2" />
            )}
            <div className="space-y-1">
              <p className="text-muted-foreground">Secret, if the code cannot be scanned:</p>
              <CopyValue value={pending.secret} />
            </div>
            <div className="space-y-1.5">
              <Label htmlFor="m-code">Code</Label>
              <Input
                id="m-code"
                inputMode="numeric"
                autoComplete="one-time-code"
                required
                autoFocus
                value={code}
                onChange={(e) => setCode(e.target.value)}
                className="max-w-40 font-mono text-lg tracking-[0.3em]"
              />
            </div>
          </form>
        )}
        <DialogFooter>
          <Button variant="outline" onClick={() => close(false)}>
            Cancel
          </Button>
          {!pending ? (
            <Button type="submit" form="enroll-start" disabled={start.isPending}>
              Continue
            </Button>
          ) : (
            <Button type="submit" form="enroll-verify" disabled={verify.isPending}>
              Confirm
            </Button>
          )}
        </DialogFooter>
      </DialogContent>
    </Dialog>
  )
}
