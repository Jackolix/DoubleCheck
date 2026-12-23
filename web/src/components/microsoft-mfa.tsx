import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { Loader2 } from "lucide-react"
import { useEffect, useState } from "react"
import { toast } from "sonner"

import { api, call, errorMessage, type Schemas } from "@/api/client"
import { ErrorNote, LoadingRows } from "@/components/common"
import { NumberField, Toggle } from "@/components/settings-fields"
import { Button } from "@/components/ui/button"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"

type Config = Schemas["MicrosoftMfaConfig"]

/** How Microsoft asks users for their second factor. It is saved apart from the other settings. */
export function MicrosoftMfaFields({ readOnly }: { readOnly: boolean }) {
  const qc = useQueryClient()
  const config = useQuery({ queryKey: ["microsoft-mfa"], queryFn: () => call(api.GET("/microsoft-mfa")) })
  const [c, setC] = useState<Config | null>(null)
  const [secret, setSecret] = useState("")
  const [username, setUsername] = useState("")
  useEffect(() => {
    if (config.data) setC(config.data)
  }, [config.data])

  const input = () => ({
    enabled: c!.enabled,
    mode: c!.mode,
    entra_tenant_id: c!.entra_tenant_id,
    client_id: c!.client_id,
    server: c!.server,
    timeout_seconds: c!.timeout_seconds,
    allow_unsigned: c!.allow_unsigned,
    secret: secret || undefined,
  })
  const save = useMutation({
    mutationFn: () => call(api.PUT("/microsoft-mfa", { body: input() })),
    onSuccess: (d) => {
      qc.setQueryData(["microsoft-mfa"], d)
      setSecret("")
      toast.success("Microsoft MFA settings saved")
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  const test = useMutation({
    mutationFn: () => call(api.POST("/microsoft-mfa/test", { body: { ...input(), username: username.trim() || undefined } })),
    onError: (e) => toast.error(errorMessage(e)),
  })

  if (!c) return config.error ? <ErrorNote error={config.error} /> : <LoadingRows />
  const set = (patch: Partial<Config>) => {
    setC({ ...c, ...patch })
    test.reset()
  }
  const phone = c.mode === "phone"
  const dirty = secret !== "" || JSON.stringify(c) !== JSON.stringify(config.data)

  return (
    <form
      className="space-y-4"
      onSubmit={(e) => {
        e.preventDefault()
        save.mutate()
      }}
    >
      <Toggle
        label="Use Microsoft MFA"
        hint="Then allow it in the policies of the users who should use it. Update the machines to this server's client first: older clients refuse users who have no other second factor."
        checked={c.enabled}
        disabled={readOnly}
        onChange={(enabled) => set({ enabled })}
      />
      <fieldset className="space-y-2" disabled={readOnly}>
        <legend className="mb-2 text-sm font-medium">How Microsoft asks</legend>
        <ModeOption
          name="phone"
          label="Sign-in on the phone"
          hint="Users scan a QR code at the Windows sign-in and sign in at Microsoft on their phone. For all Entra ID accounts, with or without an Active Directory."
          checked={phone}
          onSelect={() => set({ mode: "phone" })}
        />
        <ModeOption
          name="nps"
          label="Network Policy Server"
          hint="Microsoft's extension for this Windows Server role sends the notification or asks for a code. For Active Directory accounts that are synced to Entra ID."
          checked={!phone}
          onSelect={() => set({ mode: "nps" })}
        />
      </fieldset>
      {phone ? (
        <>
          <div className="space-y-1.5">
            <Label htmlFor="ms-redirect">Redirect URI</Label>
            {c.redirect_uri ? (
              <>
                <Input id="ms-redirect" value={c.redirect_uri} readOnly onFocus={(e) => e.target.select()} />
                <p className="text-xs text-muted-foreground">
                  Create an app registration in Entra ID with this redirect URI (platform Web), turn on ID tokens, and add the optional claim amr to the ID token.
                </p>
              </>
            ) : (
              <p id="ms-redirect" className="rounded-md bg-locked-soft px-3 py-2.5 text-xs">
                Phones need an https address of this server. Set DOUBLECHECK_PUBLIC_URL, for example to https://2fa.example.com, and restart the server.
              </p>
            )}
          </div>
          <div className="space-y-1.5">
            <Label htmlFor="ms-tenant">Directory (tenant) ID</Label>
            <Input id="ms-tenant" value={c.entra_tenant_id} disabled={readOnly} spellCheck={false} onChange={(e) => set({ entra_tenant_id: e.target.value })} />
          </div>
          <div className="space-y-1.5">
            <Label htmlFor="ms-client">Application (client) ID</Label>
            <Input id="ms-client" value={c.client_id} disabled={readOnly} spellCheck={false} onChange={(e) => set({ client_id: e.target.value })} />
            <p className="text-xs text-muted-foreground">Both are on the overview page of the app registration. No client secret is needed.</p>
          </div>
        </>
      ) : (
        <>
          <div className="space-y-1.5">
            <Label htmlFor="ms-server">Network Policy Server</Label>
            <Input id="ms-server" value={c.server} disabled={readOnly} onChange={(e) => set({ server: e.target.value })} placeholder="nps01.corp.example.com" />
            <p className="text-xs text-muted-foreground">With a port if it is not 1812 (UDP).</p>
          </div>
          <div className="space-y-1.5">
            <Label htmlFor="ms-secret">Shared secret</Label>
            <Input
              id="ms-secret"
              type="password"
              value={secret}
              disabled={readOnly}
              autoComplete="new-password"
              onChange={(e) => {
                setSecret(e.target.value)
                test.reset()
              }}
            />
            <p className="text-xs text-muted-foreground">
              {c.has_secret ? "Saved. Leave empty to keep it. Enter it again when the server changes." : "Of the RADIUS client that the Network Policy Server has for this server."}
            </p>
          </div>
          <NumberField
            id="ms-timeout"
            label="Wait for the user for"
            suffix="seconds"
            value={c.timeout_seconds}
            min={30}
            max={180}
            disabled={readOnly}
            onChange={(timeout_seconds) => set({ timeout_seconds })}
          />
          <Toggle
            label="Accept answers without a Message-Authenticator"
            hint="Someone in the network between the two servers can forge such answers. Leave this off, and update the Network Policy Server instead."
            checked={c.allow_unsigned}
            disabled={readOnly}
            onChange={(allow_unsigned) => set({ allow_unsigned })}
          />
        </>
      )}
      {!readOnly && (
        <>
          {phone ? (
            <div className="space-y-1.5">
              <Button type="button" variant="outline" disabled={!c.redirect_uri || !c.client_id || !c.entra_tenant_id || test.isPending} onClick={() => test.mutate()}>
                {test.isPending && <Loader2 className="size-4 animate-spin" />} Test
              </Button>
              <p className="text-xs text-muted-foreground">Checks the tenant and gives you a page where you can try a sign-in.</p>
            </div>
          ) : (
            <div className="space-y-1.5">
              <Label htmlFor="ms-user">Test with a user</Label>
              <div className="flex gap-2">
                <Input id="ms-user" value={username} onChange={(e) => setUsername(e.target.value)} placeholder="CORP\jsmith" />
                <Button type="button" variant="outline" disabled={!c.server || test.isPending} onClick={() => test.mutate()}>
                  {test.isPending && <Loader2 className="size-4 animate-spin" />} Test
                </Button>
              </div>
              <p className="text-xs text-muted-foreground">Microsoft asks this user on their phone. Leave it empty to test only the connection.</p>
            </div>
          )}
          {test.data && (
            <p role="status" className={`rounded-md px-3 py-2.5 text-xs ${test.data.ok ? "border bg-muted/40" : "bg-locked-soft"}`}>
              {test.data.message}
              {test.data.url && (
                <>
                  {" "}
                  <a className="font-medium underline" href={test.data.url} target="_blank" rel="noopener noreferrer">
                    Open the test page
                  </a>
                </>
              )}
            </p>
          )}
          <Button type="submit" disabled={!dirty || save.isPending}>
            Save Microsoft MFA
          </Button>
        </>
      )}
    </form>
  )
}

function ModeOption({ name, label, hint, checked, onSelect }: { name: string; label: string; hint: string; checked: boolean; onSelect: () => void }) {
  return (
    <label className="flex cursor-pointer items-start gap-3 rounded-md border px-3 py-2.5 has-checked:border-primary has-disabled:cursor-default">
      <input type="radio" name="ms-mode" value={name} checked={checked} onChange={onSelect} className="mt-1 accent-primary" />
      <span className="space-y-0.5">
        <span className="block text-sm font-medium">{label}</span>
        <span className="block text-xs text-muted-foreground">{hint}</span>
      </span>
    </label>
  )
}
