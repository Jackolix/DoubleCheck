import { keepPreviousData, useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { ArrowLeft, Search, Trash2 } from "lucide-react"
import { useEffect, useState } from "react"
import { Link, useNavigate, useParams, useSearchParams } from "react-router"
import { toast } from "sonner"

import { api, call, errorMessage, type Machine } from "@/api/client"
import { ActivityList } from "@/components/activity"
import { CopyValue, Empty, ErrorNote, Facts, LoadingRows, Page, Pager, Section, Tag } from "@/components/common"
import { useConfirm } from "@/components/confirm"
import { Button } from "@/components/ui/button"
import { Input } from "@/components/ui/input"
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from "@/components/ui/table"
import { Textarea } from "@/components/ui/textarea"
import { clockTolerance, dateTime, duration, relative } from "@/lib/format"
import { useRole } from "@/lib/session"

function seenRecently(m: Machine) {
  return m.last_seen_at && Date.now() - new Date(m.last_seen_at).getTime() < 24 * 3600_000
}

/** How far the machine's clock is from the server's, when that is worth a warning. */
function clockOff(m: Machine): string | null {
  const s = m.clock_skew_seconds
  if (s == null || Math.abs(s) <= clockTolerance) return null
  return `${duration(s)} ${s > 0 ? "ahead" : "behind"}`
}

function MachineState({ m }: { m: Machine }) {
  if (!m.enabled) return <Tag tone="fail">Blocked</Tag>
  if (!seenRecently(m)) return <Tag tone="locked">Quiet</Tag>
  return <Tag tone="ok">Online</Tag>
}

export function MachinesPage() {
  const [params, setParams] = useSearchParams()
  const navigate = useNavigate()
  const page = Number(params.get("page") || 1)
  const [q, setQ] = useState(params.get("q") || "")
  const [dq, setDq] = useState(q)
  useEffect(() => {
    const t = setTimeout(() => setDq(q), 250)
    return () => clearTimeout(t)
  }, [q])

  const machines = useQuery({
    queryKey: ["machines", { page, q: dq }],
    queryFn: () => call(api.GET("/machines", { params: { query: { page, page_size: 50, q: dq || undefined } } })),
    placeholderData: keepPreviousData,
  })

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
      <div className="relative mb-4 w-full max-w-xs">
        <Search className="pointer-events-none absolute top-1/2 left-2.5 size-4 -translate-y-1/2 text-muted-foreground" />
        <Input className="pl-8" placeholder="Search host name, GUID or IP" value={q} onChange={(e) => setQ(e.target.value)} aria-label="Search machines" />
      </div>
      {machines.isPending ? (
        <LoadingRows />
      ) : machines.error ? (
        <ErrorNote error={machines.error} />
      ) : machines.data.items.length === 0 ? (
        <Empty
          title={dq ? "No machines match" : "No machines yet"}
          action={
            !dq && (
              <Button asChild>
                <Link to="/enrollment-tokens">Create an enrollment token</Link>
              </Button>
            )
          }
        >
          {!dq && "Install the DoubleCheck client with an enrollment token; the machine shows up here after its first start."}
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
                      </span>
                    </TableCell>
                    <TableCell className="text-muted-foreground">{relative(m.last_seen_at)}</TableCell>
                    <TableCell className="font-mono text-xs">{m.ip_address}</TableCell>
                    <TableCell className="text-muted-foreground">{m.client_version || "unknown"}</TableCell>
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

export function MachineDetailPage() {
  const { id = "" } = useParams()
  const qc = useQueryClient()
  const navigate = useNavigate()
  const { canWrite } = useRole()
  const [ask, confirmDialog] = useConfirm()
  const [notes, setNotes] = useState<string | null>(null)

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
                    body: "Its credential stops working at once. Users cannot sign in there with a second factor until the client registers again with an enrollment token. The machine's local accounts and their second factors are removed too.",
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
      <Section title="Details">
        <Facts
          items={[
            ["Machine GUID", <CopyValue value={m.machine_guid} />],
            ["Operating system", m.os_version || "unknown"],
            ["Client version", m.client_version || "unknown"],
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
      {confirmDialog}
    </Page>
  )
}
