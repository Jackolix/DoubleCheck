import { useMutation, useQueryClient } from "@tanstack/react-query"
import { useState } from "react"
import { toast } from "sonner"

import { api, call, errorMessage, type Schemas } from "@/api/client"
import { CopyValue, Page, Section, Tag } from "@/components/common"
import { Button } from "@/components/ui/button"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"
import { useMe } from "@/lib/session"

export function AccountPage() {
  const { data: me } = useMe()
  const qc = useQueryClient()
  const [pw, setPw] = useState({ current: "", next: "", repeat: "" })
  const [setup, setSetup] = useState<Schemas["TotpSetup"] | null>(null)
  const [code, setCode] = useState("")
  const [disablePw, setDisablePw] = useState("")
  const refreshMe = () => qc.invalidateQueries({ queryKey: ["me"] })
  const onError = (e: unknown) => toast.error(errorMessage(e))

  const change = useMutation({
    mutationFn: () => {
      if (pw.next !== pw.repeat) throw new Error("The new passwords do not match.")
      return call(api.POST("/auth/password", { body: { current_password: pw.current, new_password: pw.next } }))
    },
    onSuccess: () => {
      setPw({ current: "", next: "", repeat: "" })
      toast.success("Password changed. Other sessions were signed out.")
    },
    onError,
  })
  const begin = useMutation({ mutationFn: () => call(api.POST("/auth/mfa/setup")), onSuccess: setSetup, onError })
  const enable = useMutation({
    mutationFn: () => call(api.POST("/auth/mfa/enable", { body: { code } })),
    onSuccess: () => {
      setSetup(null)
      setCode("")
      refreshMe()
      toast.success("Two-factor sign-in is on")
    },
    onError,
  })
  const disable = useMutation({
    mutationFn: () => call(api.POST("/auth/mfa/disable", { body: { password: disablePw } })),
    onSuccess: () => {
      setDisablePw("")
      refreshMe()
      toast.success("Two-factor sign-in is off")
    },
    onError,
  })

  if (!me) return null
  return (
    <Page title="Account and sign-in" description={`${me.admin.name}, ${me.admin.email}`}>
      <div className="grid gap-8 lg:grid-cols-2">
        <Section
          title="Two-factor sign-in for this console"
          description="Protect the console the same way DoubleCheck protects Windows."
          actions={me.admin.mfa_enabled ? <Tag tone="ok">On</Tag> : <Tag tone="locked">Off</Tag>}
        >
          <div className="rounded-lg border bg-card p-5">
            {me.admin.mfa_enabled ? (
              <form
                className="space-y-3"
                onSubmit={(e) => {
                  e.preventDefault()
                  disable.mutate()
                }}
              >
                <p>You enter a code from your authenticator app after your password.</p>
                <Label htmlFor="dis-pw">Password, to turn it off</Label>
                <Input id="dis-pw" type="password" required value={disablePw} onChange={(e) => setDisablePw(e.target.value)} autoComplete="current-password" />
                <Button type="submit" variant="outline" disabled={disable.isPending}>
                  Turn off
                </Button>
              </form>
            ) : setup ? (
              <form
                className="space-y-4"
                onSubmit={(e) => {
                  e.preventDefault()
                  enable.mutate()
                }}
              >
                <p>Scan this with your authenticator app, then enter the code it shows.</p>
                <img src={setup.qr_code_image} alt="QR code for your authenticator app" className="size-48 rounded-md bg-white p-2" />
                <CopyValue value={setup.secret} />
                <div className="space-y-1.5">
                  <Label htmlFor="mfa-code">Code</Label>
                  <Input
                    id="mfa-code"
                    inputMode="numeric"
                    autoComplete="one-time-code"
                    required
                    value={code}
                    onChange={(e) => setCode(e.target.value)}
                    className="max-w-40 font-mono text-lg tracking-[0.3em]"
                  />
                </div>
                <Button type="submit" disabled={enable.isPending}>
                  Turn on
                </Button>
              </form>
            ) : (
              <Button onClick={() => begin.mutate()} disabled={begin.isPending}>
                Set up two-factor sign-in
              </Button>
            )}
          </div>
        </Section>

        <Section title="Password">
          <form
            className="space-y-3 rounded-lg border bg-card p-5"
            onSubmit={(e) => {
              e.preventDefault()
              change.mutate()
            }}
          >
            <div className="space-y-1.5">
              <Label htmlFor="pw-cur">Current password</Label>
              <Input id="pw-cur" type="password" required value={pw.current} onChange={(e) => setPw({ ...pw, current: e.target.value })} autoComplete="current-password" />
            </div>
            <div className="space-y-1.5">
              <Label htmlFor="pw-new">New password</Label>
              <Input id="pw-new" type="password" minLength={12} required value={pw.next} onChange={(e) => setPw({ ...pw, next: e.target.value })} autoComplete="new-password" />
            </div>
            <div className="space-y-1.5">
              <Label htmlFor="pw-rep">Repeat new password</Label>
              <Input id="pw-rep" type="password" required value={pw.repeat} onChange={(e) => setPw({ ...pw, repeat: e.target.value })} autoComplete="new-password" />
            </div>
            <Button type="submit" disabled={change.isPending}>
              Change password
            </Button>
          </form>
        </Section>
      </div>
    </Page>
  )
}
