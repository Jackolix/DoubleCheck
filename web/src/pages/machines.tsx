import { keepPreviousData, useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { ArrowLeft, Download, LifeBuoy, Search, Trash2 } from "lucide-react"
import { useEffect, useState } from "react"
import { Link, useNavigate, useParams, useSearchParams } from "react-router"
import { toast } from "sonner"

import { api, call, errorMessage, type Machine, type Schemas } from "@/api/client"
import { ActivityList } from "@/components/activity"
import { CopyValue, Empty, ErrorNote, Facts, LoadingRows, Page, Pager, Section, Tag } from "@/components/common"
import { useConfirm } from "@/components/confirm"
import { Button } from "@/components/ui/button"
import { Dialog, DialogContent, DialogDescription, DialogFooter, DialogHeader, DialogTitle } from "@/components/ui/dialog"
import { Input } from "@/components/ui/input"
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from "@/components/ui/table"
import { Textarea } from "@/components/ui/textarea"
import { ToggleGroup, ToggleGroupItem } from "@/components/ui/toggle-group"
import { clockTolerance, dateTime, duration, relative } from "@/lib/format"
import { useMeta, useRole } from "@/lib/session"

function seenRecently(m: Machine) {
  return m.last_seen_at && Date.now() - new Date(m.last_seen_at).getTime() < 24 * 3600_000
}

/** How far the machine's clock is from the server's, when that is worth a warning. */
function clockOff(m: Machine): string | null {
  const s = m.clock_skew_seconds
  if (s == null || Math.abs(s) <= clockTolerance) return null
  return `${duration(s)} ${s > 0 ? "ahead" : "behind"}`
}

/** The client's version. Old clients all said 1.1.0, whatever their real version was. */
function clientVersion(m: Machine): string {
  if (m.client_version === "1.1.0") return "not reported"
  return m.client_version || "unknown"
}

/** What the list says about an outdated client. */
function UpdateTag({ m }: { m: Machine }) {
  if (m.update_state === "none") return null
  if (m.update_state === "waiting") return <Tag tone="locked">Update waiting</Tag>
  if (m.update_state === "failed") return <Tag tone="fail">Update failed</Tag>
  return <Tag tone="locked">Outdated</Tag>
}

/** Asks one machine, or every one with an outdated client, to install the update. */
function useUpdateNow() {
  const qc = useQueryClient()
  return useMutation({
    mutationFn: (machineId?: string) => call(api.POST("/client-updates", { body: { machine_id: machineId } })),
    onSuccess: (r, machineId) => {
      qc.invalidateQueries({ queryKey: ["machine"] })
      qc.invalidateQueries({ queryKey: ["machines"] })
      qc.invalidateQueries({ queryKey: ["audit"] })
      if (machineId) toast.success("The machine updates the next time it checks in")
      else if (r.machines === 0) toast.info("No outdated machine can update itself. Install the new MSI on them once.")
      else toast.success(r.machines === 1 ? "1 machine updates the next time it checks in" : `${r.machines} machines update the next time they check in`)
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
}

/** Explains an outdated client on the machine's page, and what can be done. */
function UpdateNotice({ m, server, canWrite }: { m: Machine; server?: string; canWrite: boolean }) {
  const updateNow = useUpdateNow()
  if (m.update_state === "none") return null
  const failed = m.update_state === "failed"
  return (
    <div
      className={`mb-6 flex flex-wrap items-center justify-between gap-3 rounded-lg border px-4 py-3 ${failed ? "border-fail/30 bg-fail-soft" : "border-locked/30 bg-locked-soft"}`}
    >
      <p className="max-w-3xl">
        This machine's client is older than the server{server && ` (${server})`}.{" "}
        {m.update_state === "manual" &&
          "It has not asked for an update yet, or this server was built without the client. Clients up to 2.6.1 cannot update themselves: install the MSI of the server's version over it once; the machine keeps its registration and settings. Newer ones ask within 20 minutes after they were installed."}
        {m.update_state === "available" && "It can update itself, but only does so when you ask for it."}
        {m.update_state === "waiting" && "It installs the update the next time it checks in."}
        {failed && (
          <>
            The last attempt to update it failed {relative(m.update_failed_at)}, and the old client stays:{" "}
            <span className="font-medium">{m.update_error}</span>
          </>
        )}
      </p>
      {canWrite && m.enabled && (failed || m.update_state === "available") && (
        <Button variant="outline" size="sm" disabled={updateNow.isPending} onClick={() => updateNow.mutate(m.id)}>
          <Download className="size-4" /> {failed ? "Try again" : "Update now"}
        </Button>
      )}
    </div>
  )
}

function MachineState({ m }: { m: Machine }) {
  if (!m.enabled) return <Tag tone="fail">Blocked</Tag>
  if (!seenRecently(m)) return <Tag tone="locked">Quiet</Tag>
  return <Tag tone="ok">Online</Tag>
}

/** The filters of the list, by their name in the address. */
const filters: { value: string; label: string; empty: string }[] = [
  { value: "outdated", label: "Outdated client", empty: "No outdated clients" },
  { value: "inactive", label: "Not seen for 7 days", empty: "Every machine was seen within 7 days" },
  { value: "no_recovery_code", label: "No recovery code", empty: "Every machine has a recovery code" },
  { value: "offline_sign_in", label: "Offline sign-in", empty: "No machine can check codes offline" },
]

export function MachinesPage() {
  const [params, setParams] = useSearchParams()
  const navigate = useNavigate()
  const page = Number(params.get("page") || 1)
  const outdated = params.get("outdated") === "true"
  const filter = filters.find((f) => f.value === (outdated ? "outdated" : params.get("status")))
  const status = outdated ? undefined : (filter?.value as Schemas["MachineStatusFilter"] | undefined)
  const { canWrite } = useRole()
  const updateNow = useUpdateNow()
  const [q, setQ] = useState(params.get("q") || "")
  const [dq, setDq] = useState(q)
  useEffect(() => {
    const t = setTimeout(() => setDq(q), 250)
    return () => clearTimeout(t)
  }, [q])

  const machines = useQuery({
    queryKey: ["machines", { page, q: dq, outdated, status }],
    queryFn: () => call(api.GET("/machines", { params: { query: { page, page_size: 50, q: dq || undefined, outdated: outdated || undefined, status } } })),
    placeholderData: keepPreviousData,
  })

  const setFilter = (f: string) => {
    if (!f) return
    const p = new URLSearchParams(params)
    p.delete("outdated")
    p.delete("status")
    if (f === "outdated") p.set("outdated", "true")
    else if (f !== "all") p.set("status", f)
    p.delete("page")
    setParams(p)
  }

  return (
    <Page
      title="Machines"
      description="Windows computers with the DoubleCheck client. A machine registers itself with an enrollment token when the client is installed."
      actions={
        <Button asChild variant="outline">
          <Link to="/enrollment-tokens">Enrollment tokens</Link>
        </Button>
      }
    >
      <div className="mb-4 flex flex-wrap items-center gap-3">
        <div className="relative w-full max-w-xs">
          <Search className="pointer-events-none absolute top-1/2 left-2.5 size-4 -translate-y-1/2 text-muted-foreground" />
          <Input className="pl-8" placeholder="Search host name, GUID or IP" value={q} onChange={(e) => setQ(e.target.value)} aria-label="Search machines" />
        </div>
        <ToggleGroup type="single" value={filter?.value ?? "all"} onValueChange={setFilter} variant="outline" size="sm" className="flex-wrap" aria-label="Filter machines">
          <ToggleGroupItem value="all" className="px-3">All</ToggleGroupItem>
          {filters.map((f) => (
            <ToggleGroupItem key={f.value} value={f.value} className="px-3">{f.label}</ToggleGroupItem>
          ))}
        </ToggleGroup>
        {outdated && canWrite && !!machines.data?.total && (
          <Button variant="outline" size="sm" className="ml-auto" disabled={updateNow.isPending} onClick={() => updateNow.mutate(undefined)}>
            <Download className="size-4" /> Update all now
          </Button>
        )}
      </div>
      {machines.isPending ? (
        <LoadingRows />
      ) : machines.error ? (
        <ErrorNote error={machines.error} />
      ) : machines.data.items.length === 0 ? (
        <Empty
          title={dq ? "No machines match" : filter ? filter.empty : "No machines yet"}
          action={
            !dq && !filter && (
              <Button asChild>
                <Link to="/enrollment-tokens">Create an enrollment token</Link>
              </Button>
            )
          }
        >
          {!dq && !filter && "Install the DoubleCheck client with an enrollment token; the machine shows up here after its first start."}
        </Empty>
      ) : (
        <>
          <div className="overflow-x-auto rounded-lg border bg-card">
            <Table>
              <TableHeader>
                <TableRow>
                  <TableHead>Host name</TableHead>
                  <TableHead>Status</TableHead>
                  <TableHead>Last seen</TableHead>
                  <TableHead>IP address</TableHead>
                  <TableHead>Client</TableHead>
                  <TableHead>Registered with</TableHead>
                </TableRow>
              </TableHeader>
              <TableBody>
                {machines.data.items.map((m) => (
                  <TableRow key={m.id} className="cursor-pointer" onClick={() => navigate(`/machines/${m.id}`)}>
                    <TableCell className="font-medium">{m.hostname}</TableCell>
                    <TableCell>
                      <span className="flex flex-wrap gap-1">
                        <MachineState m={m} />
                        {clockOff(m) && <Tag tone="locked">Clock {clockOff(m)}</Tag>}
                        <UpdateTag m={m} />
                      </span>
                    </TableCell>
                    <TableCell className="text-muted-foreground">{relative(m.last_seen_at)}</TableCell>
                    <TableCell className="font-mono text-xs">{m.ip_address}</TableCell>
                    <TableCell className="text-muted-foreground">{clientVersion(m)}</TableCell>
                    <TableCell className="text-muted-foreground">{m.registered_via === "automatic" ? "Automatic registration" : m.registered_via}</TableCell>
                  </TableRow>
                ))}
              </TableBody>
            </Table>
          </div>
          <Pager
            page={machines.data.page}
            pageSize={machines.data.page_size}
            total={machines.data.total}
            onPage={(p) => setParams({ ...Object.fromEntries(params), page: String(p) })}
          />
        </>
      )}
    </Page>
  )
}

/** The machine's recovery code, shown once it was asked for. */
function RecoveryCodeDialog({ machine, codes, onClose }: { machine: Machine; codes: Schemas["RecoveryCode"][] | null; onClose: () => void }) {
  return (
    <Dialog open={codes !== null} onOpenChange={(open) => !open && onClose()}>
      <DialogContent>
        <DialogHeader>
          <DialogTitle>Recovery code of {machine.hostname}</DialogTitle>
          <DialogDescription>
            It replaces the verification code for one sign-in at this machine. The Windows password is still needed.
          </DialogDescription>
        </DialogHeader>
        {codes?.length ? (
          <>
            <CopyValue value={codes[0].code} reveal />
            {codes.length > 1 && (
              <p>
                If the machine does not accept it, it already has its next code: <CopyValue value={codes[1].code} reveal className="mt-1" />
              </p>
            )}
            <ul className="list-disc space-y-1 pl-5 text-muted-foreground">
              <li>Make sure you know who is asking before you read it out.</li>
              <li>At the sign-in, enter the Windows password first, then this code in place of the verification code.</li>
              <li>The same code unlocks the screen again until that person signs out.</li>
              <li>The machine gets a new code when this one was used, and at its first contact after 24 hours.</li>
            </ul>
          </>
        ) : (
          <p>
            This machine has no recovery code. It fetches one the next time its sign-in screen reaches the server, if its
            client is new enough.
          </p>
        )}
        <DialogFooter>
          <Button onClick={onClose}>Done</Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  )
}

export function MachineDetailPage() {
  const { id = "" } = useParams()
  const qc = useQueryClient()
  const navigate = useNavigate()
  const { canWrite } = useRole()
  const meta = useMeta()
  const [ask, confirmDialog] = useConfirm()
  const [notes, setNotes] = useState<string | null>(null)
  const [codes, setCodes] = useState<Schemas["RecoveryCode"][] | null>(null)

  const machine = useQuery({
    queryKey: ["machine", id],
    queryFn: () => call(api.GET("/machines/{machineId}", { params: { path: { machineId: id } } })),
  })
  const activity = useQuery({
    queryKey: ["audit", { machine_id: id }],
    queryFn: () => call(api.GET("/audit-events", { params: { query: { machine_id: id, page_size: 20 } } })),
  })
  const update = useMutation({
    mutationFn: (body: { enabled?: boolean; notes?: string }) =>
      call(api.PATCH("/machines/{machineId}", { params: { path: { machineId: id } }, body })),
    onSuccess: (m) => {
      qc.setQueryData(["machine", id], m)
      qc.invalidateQueries({ queryKey: ["machines"] })
      setNotes(null)
      toast.success("Saved")
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  const showCodes = useMutation({
    mutationFn: () => call(api.POST("/machines/{machineId}/recovery-codes", { params: { path: { machineId: id } } })),
    onSuccess: (r) => {
      setCodes(r.items)
      qc.invalidateQueries({ queryKey: ["audit"] })
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  const remove = useMutation({
    mutationFn: () => call(api.DELETE("/machines/{machineId}", { params: { path: { machineId: id } } })),
    onSuccess: () => {
      qc.invalidateQueries({ queryKey: ["machines"] })
      navigate("/machines")
    },
    onError: (e) => toast.error(errorMessage(e)),
  })

  const back = (
    <Button asChild variant="ghost" size="sm" className="-ml-2">
      <Link to="/machines">
        <ArrowLeft className="size-4" /> Machines
      </Link>
    </Button>
  )
  if (machine.isPending) return <Page title="Machine" back={back}><LoadingRows /></Page>
  if (machine.error) return <Page title="Machine" back={back}><ErrorNote error={machine.error} /></Page>
  const m = machine.data

  return (
    <Page
      back={back}
      title={m.hostname}
      description={<MachineState m={m} />}
      actions={
        canWrite && (
          <>
            <Button variant="outline" onClick={() => update.mutate({ enabled: !m.enabled })}>
              {m.enabled ? "Block machine" : "Unblock machine"}
            </Button>
            <Button
              variant="outline"
              onClick={async () => {
                if (
                  await ask({
                    title: `Remove ${m.hostname}?`,
                    body: "Its credential stops working at once. Users cannot sign in there with a second factor until the client registers again with an enrollment token. The machine's local accounts and their second factors are removed too, and its recovery code can no longer be read.",
                    action: "Remove machine",
                    destructive: true,
                  })
                )
                  remove.mutate()
              }}
            >
              <Trash2 className="size-4" /> Remove
            </Button>
          </>
        )
      }
    >
      {!m.enabled && (
        <p className="mb-6 rounded-lg border border-fail/30 bg-fail-soft px-4 py-3">
          This machine is blocked: the server rejects its requests, so users there cannot pass the second factor online.
        </p>
      )}
      {clockOff(m) && (
        <p className="mb-6 rounded-lg border border-locked/30 bg-locked-soft px-4 py-3">
          This machine's clock is {clockOff(m)} the server's. Signing in online still works. Offline sign-in does not: the
          machine then checks codes against its own clock. Correct the time on the machine.
        </p>
      )}
      <UpdateNotice m={m} server={meta.data?.version} canWrite={canWrite} />
      <Section title="Details">
        <Facts
          items={[
            ["Machine GUID", <CopyValue value={m.machine_guid} />],
            ["Operating system", m.os_version || "unknown"],
            ["Client version", clientVersion(m)],
            ["IP address", <span className="font-mono">{m.ip_address || "unknown"}</span>],
            ["TPM", m.tpm_available ? "Available: offline secrets are sealed with the TPM" : "Not reported"],
            ["Registered", `${dateTime(m.created_at)} with ${m.registered_via === "automatic" ? "automatic registration" : `token "${m.registered_via}"`}`],
            [
              "Clock",
              m.clock_skew_seconds == null
                ? "Not reported"
                : clockOff(m)
                  ? `${clockOff(m)} the server's`
                  : "In step with the server's",
            ],
            ["Last seen", relative(m.last_seen_at)],
          ]}
        />
      </Section>
      <Section
        title="Recovery code"
        description="For someone who has the Windows password but cannot use a second factor, for example a lost phone on a PC without a network. Works for one sign-in, also while the machine cannot reach the server."
        actions={
          canWrite && (
            <Button variant="outline" size="sm" disabled={showCodes.isPending} onClick={() => showCodes.mutate()}>
              <LifeBuoy className="size-4" /> Show code
            </Button>
          )
        }
      >
        <p className="text-muted-foreground">
          {m.recovery_code_at
            ? "Ready. Showing the code is recorded in the activity log."
            : "The machine has no code now. It fetches one the next time its sign-in screen reaches the server, if its client is new enough."}
        </p>
      </Section>
      <Section title="Notes" description="For your team: location, owner, ticket numbers.">
        <Textarea
          value={notes ?? m.notes}
          onChange={(e) => setNotes(e.target.value)}
          rows={3}
          disabled={!canWrite}
          className="max-w-2xl bg-card"
        />
        {notes !== null && notes !== m.notes && (
          <div className="mt-2 flex gap-2">
            <Button size="sm" onClick={() => update.mutate({ notes })}>
              Save notes
            </Button>
            <Button size="sm" variant="ghost" onClick={() => setNotes(null)}>
              Discard
            </Button>
          </div>
        )}
      </Section>
      <Section title="Activity">
        {activity.data?.items.length ? <ActivityList events={activity.data.items} hideMachine /> : <p className="text-muted-foreground">No activity yet.</p>}
      </Section>
      <RecoveryCodeDialog machine={m} codes={codes} onClose={() => setCodes(null)} />
      {confirmDialog}
    </Page>
  )
}
