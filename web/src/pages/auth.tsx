import { useMutation, useQueryClient } from "@tanstack/react-query"
import { Loader2 } from "lucide-react"
import { useState, type FormEvent, type ReactNode } from "react"
import { Navigate, useNavigate, useSearchParams } from "react-router"

import { api, call, errorMessage, type Me } from "@/api/client"
import { ClockWarning } from "@/components/clock-warning"
import { Logo } from "@/components/double-check"
import { Button } from "@/components/ui/button"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"
import { FullPageSpinner, useMe, useMeta } from "@/lib/session"

function AuthFrame({ children, aside }: { children: ReactNode; aside: ReactNode }) {
  return (
    <div className="grid min-h-svh lg:grid-cols-[minmax(0,5fr)_minmax(0,6fr)]">
      <div className="hidden flex-col justify-between bg-sidebar p-10 text-sidebar-foreground lg:flex">
        <div className="flex items-center gap-2.5 text-white">
          <Logo />
          <span className="text-base font-semibold">DoubleCheck</span>
        </div>
        <div className="max-w-sm">
          <svg viewBox="0 0 120 64" className="mb-8 w-40" aria-hidden>
            <path d="M8 34l16 16 34-40" fill="none" stroke="#f3f5f4" strokeWidth="9" strokeLinecap="round" strokeLinejoin="round" />
            <path d="M42 50l34-40" fill="none" stroke="var(--brass)" strokeWidth="9" strokeLinecap="round" />
          </svg>
          {aside}
        </div>
        <p className="text-xs text-sidebar-muted">Second-factor sign-in for Windows</p>
      </div>
      <div className="flex items-center justify-center px-4 py-12">
        <div className="w-full max-w-sm">
          <div className="mb-8 flex items-center gap-2.5 lg:hidden">
            <Logo className="text-primary" />
            <span className="text-base font-semibold">DoubleCheck</span>
          </div>
          <ClockWarning className="mb-6 rounded-md px-3" />
          {children}
        </div>
      </div>
    </div>
  )
}

function Field({ id, label, hint, children }: { id: string; label: string; hint?: ReactNode; children: ReactNode }) {
  return (
    <div className="space-y-1.5">
      <Label htmlFor={id}>{label}</Label>
      {children}
      {hint && <p className="text-xs text-muted-foreground">{hint}</p>}
    </div>
  )
}

function FormError({ error }: { error: unknown }) {
  if (!error) return null
  return (
    <p className="rounded-md bg-fail-soft px-3 py-2 text-foreground" role="alert">
      {errorMessage(error)}
    </p>
  )
}

export function LoginPage() {
  const meta = useMeta()
  const me = useMe()
  const qc = useQueryClient()
  const navigate = useNavigate()
  const [params] = useSearchParams()
  const [email, setEmail] = useState("")
  const [password, setPassword] = useState("")
  const [tenant, setTenant] = useState("")
  const [code, setCode] = useState("")
  const [step, setStep] = useState<"password" | "code">("password")

  const done = (m: Me) => {
    qc.setQueryData(["me"], m)
    const next = params.get("next")
    navigate(next?.startsWith("/") && !next.startsWith("//") ? next : m.admin.role === "platform_admin" ? "/platform" : "/", {
      replace: true,
    })
  }
  const login = useMutation({
    mutationFn: () => call(api.POST("/auth/login", { body: { email, password, tenant: tenant || undefined } })),
    onSuccess: (r) => (r.status === "mfa_required" ? setStep("code") : r.me && done(r.me)),
  })
  const mfa = useMutation({
    mutationFn: () => call(api.POST("/auth/login/mfa", { body: { code } })),
    onSuccess: done,
  })

  if (meta.isPending || me.isPending) return <FullPageSpinner />
  if (meta.data?.setup_required) return <Navigate to="/setup" replace />
  if (me.data) return <Navigate to={me.data.admin.role === "platform_admin" ? "/platform" : "/"} replace />

  const multi = meta.data?.mode === "multi"
  const hostTenant = meta.data?.tenant
  const org = hostTenant?.name

  const submit = (e: FormEvent) => {
    e.preventDefault()
    if (step === "password") login.mutate()
    else mfa.mutate()
  }

  return (
    <AuthFrame
      aside={
        <p className="text-lg leading-relaxed text-white">
          Every Windows sign-in checks twice: the password, then a code only the user holds.
        </p>
      }
    >
      <h1 className="text-2xl font-semibold">{step === "code" ? "Enter your code" : org ? `Sign in to ${org}` : "Sign in"}</h1>
      <p className="mt-1 mb-6 text-muted-foreground">
        {step === "code"
          ? "Open your authenticator app and enter the 6-digit code for DoubleCheck Console."
          : "Use your DoubleCheck administrator account."}
      </p>
      <form className="space-y-4" onSubmit={submit}>
        {step === "password" ? (
          <>
            {multi && !hostTenant && (
              <Field id="tenant" label="Organization" hint="The short name of your organization. Leave empty to sign in as a platform administrator.">
                <Input id="tenant" value={tenant} onChange={(e) => setTenant(e.target.value.toLowerCase())} autoComplete="organization" />
              </Field>
            )}
            <Field id="email" label="Email">
              <Input id="email" type="email" required value={email} onChange={(e) => setEmail(e.target.value)} autoComplete="username" autoFocus />
            </Field>
            <Field id="password" label="Password">
              <Input id="password" type="password" required value={password} onChange={(e) => setPassword(e.target.value)} autoComplete="current-password" />
            </Field>
            <FormError error={login.error} />
            <Button type="submit" className="w-full" disabled={login.isPending}>
              {login.isPending && <Loader2 className="size-4 animate-spin" />} Sign in
            </Button>
          </>
        ) : (
          <>
            <Field id="code" label="Code">
              <Input
                id="code"
                inputMode="numeric"
                autoComplete="one-time-code"
                pattern="[0-9 ]*"
                maxLength={7}
                required
                autoFocus
                value={code}
                onChange={(e) => setCode(e.target.value)}
                className="font-mono text-lg tracking-[0.3em]"
              />
            </Field>
            <FormError error={mfa.error} />
            <Button type="submit" className="w-full" disabled={mfa.isPending}>
              {mfa.isPending && <Loader2 className="size-4 animate-spin" />} Verify and sign in
            </Button>
            <Button type="button" variant="ghost" className="w-full" onClick={() => setStep("password")}>
              Use a different account
            </Button>
          </>
        )}
      </form>
    </AuthFrame>
  )
}

export function SetupPage() {
  const meta = useMeta()
  const qc = useQueryClient()
  const navigate = useNavigate()
  const [form, setForm] = useState({ setup_token: "", organization_name: "", name: "", email: "", password: "", confirm: "" })
  const set = (k: keyof typeof form) => (e: React.ChangeEvent<HTMLInputElement>) => setForm({ ...form, [k]: e.target.value })
  const setup = useMutation({
    mutationFn: () => {
      if (form.password !== form.confirm) throw new Error("The passwords do not match.")
      return call(
        api.POST("/setup", {
          body: {
            setup_token: form.setup_token.trim(),
            organization_name: form.organization_name || undefined,
            name: form.name,
            email: form.email,
            password: form.password,
          },
        }),
      )
    },
    onSuccess: (me) => {
      qc.setQueryData(["me"], me)
      qc.invalidateQueries({ queryKey: ["meta"] })
      navigate(me.admin.role === "platform_admin" ? "/platform" : "/", { replace: true })
    },
  })

  if (meta.isPending) return <FullPageSpinner />
  if (!meta.data?.setup_required) return <Navigate to="/login" replace />
  const multi = meta.data.mode === "multi"

  return (
    <AuthFrame
      aside={
        <p className="text-lg leading-relaxed text-white">
          {multi
            ? "Create the first platform administrator. Platform administrators create tenants; each tenant manages its own users and machines."
            : "Create the first administrator. Afterwards you add machines with an enrollment token and users enroll a second factor at their next sign-in."}
        </p>
      }
    >
      <h1 className="text-2xl font-semibold">Set up DoubleCheck</h1>
      <p className="mt-1 mb-6 text-muted-foreground">
        The setup token is in the server log and in <span className="font-mono">setup-token.txt</span> in the data directory.
      </p>
      <form
        className="space-y-4"
        onSubmit={(e) => {
          e.preventDefault()
          setup.mutate()
        }}
      >
        <Field id="token" label="Setup token">
          <Input id="token" required value={form.setup_token} onChange={set("setup_token")} className="font-mono uppercase" autoComplete="off" autoFocus />
        </Field>
        {!multi && (
          <Field id="org" label="Organization name" hint="Shown in authenticator apps and in the console.">
            <Input id="org" value={form.organization_name} onChange={set("organization_name")} placeholder="Example Corp" />
          </Field>
        )}
        <Field id="name" label="Your name">
          <Input id="name" required value={form.name} onChange={set("name")} autoComplete="name" />
        </Field>
        <Field id="email" label="Email">
          <Input id="email" type="email" required value={form.email} onChange={set("email")} autoComplete="username" />
        </Field>
        <Field id="password" label="Password" hint="At least 12 characters.">
          <Input id="password" type="password" required minLength={12} value={form.password} onChange={set("password")} autoComplete="new-password" />
        </Field>
        <Field id="confirm" label="Repeat password">
          <Input id="confirm" type="password" required value={form.confirm} onChange={set("confirm")} autoComplete="new-password" />
        </Field>
        <FormError error={setup.error} />
        <Button type="submit" className="w-full" disabled={setup.isPending}>
          {setup.isPending && <Loader2 className="size-4 animate-spin" />} Create administrator
        </Button>
      </form>
    </AuthFrame>
  )
}
