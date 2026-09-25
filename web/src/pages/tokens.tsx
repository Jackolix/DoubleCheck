import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { Plus } from "lucide-react"
import { useState } from "react"
import { toast } from "sonner"

import { api, call, errorMessage, type EnrollmentToken, type Schemas } from "@/api/client"
import { CopyValue, Empty, ErrorNote, LoadingRows, Page, Section, Tag } from "@/components/common"
import { useConfirm } from "@/components/confirm"
import { Button } from "@/components/ui/button"
import { Dialog, DialogContent, DialogDescription, DialogFooter, DialogHeader, DialogTitle } from "@/components/ui/dialog"
import { Input } from "@/components/ui/input"
import { Label } from "@/components/ui/label"
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from "@/components/ui/table"
import { dateTime } from "@/lib/format"
import { useRole } from "@/lib/session"

function tokenState(t: EnrollmentToken) {
  if (!t.enabled) return <Tag>Disabled</Tag>
  if (t.expires_at && new Date(t.expires_at) < new Date()) return <Tag tone="locked">Expired</Tag>
  if (t.max_uses != null && t.uses >= t.max_uses) return <Tag tone="locked">Used up</Tag>
  return <Tag tone="ok">Usable</Tag>
}

export function TokensPage() {
  const qc = useQueryClient()
  const { canWrite } = useRole()
  const [ask, confirmDialog] = useConfirm()
  const [creating, setCreating] = useState(false)
  const [created, setCreated] = useState<Schemas["CreatedEnrollmentToken"] | null>(null)

  const tokens = useQuery({ queryKey: ["tokens"], queryFn: () => call(api.GET("/enrollment-tokens")) })
  const update = useMutation({
    mutationFn: ({ t, enabled }: { t: EnrollmentToken; enabled: boolean }) =>
      call(api.PATCH("/enrollment-tokens/{tokenId}", { params: { path: { tokenId: t.id } }, body: { enabled } })),
    onSuccess: () => qc.invalidateQueries({ queryKey: ["tokens"] }),
    onError: (e) => toast.error(errorMessage(e)),
  })
  const remove = useMutation({
    mutationFn: (t: EnrollmentToken) => call(api.DELETE("/enrollment-tokens/{tokenId}", { params: { path: { tokenId: t.id } } })),
    onSuccess: () => qc.invalidateQueries({ queryKey: ["tokens"] }),
    onError: (e) => toast.error(errorMessage(e)),
  })

  return (
    <Page
      title="Enrollment tokens"
      description="A token lets the DoubleCheck client register a machine with this server. Put it into the installer command or your deployment tool (Group Policy, Intune, SCCM)."
      actions={
        canWrite && (
          <Button onClick={() => setCreating(true)}>
            <Plus className="size-4" /> Create token
          </Button>
        )
      }
    >
      {tokens.isPending ? (
        <LoadingRows />
      ) : tokens.error ? (
        <ErrorNote error={tokens.error} />
      ) : tokens.data.length === 0 ? (
        <Empty
          title="No enrollment tokens"
          action={canWrite && <Button onClick={() => setCreating(true)}>Create token</Button>}
        >
          Create one token per rollout, for example "Office laptops 2026". You can limit how often and how long it can be used.
        </Empty>
      ) : (
        <div className="overflow-x-auto rounded-lg border bg-card">
          <Table>
            <TableHeader>
              <TableRow>
                <TableHead>Name</TableHead>
                <TableHead>Token starts with</TableHead>
                <TableHead>Status</TableHead>
                <TableHead className="text-right">Machines</TableHead>
                <TableHead>Expires</TableHead>
                <TableHead>Created</TableHead>
                <TableHead className="w-40" />
              </TableRow>
            </TableHeader>
            <TableBody>
              {tokens.data.map((t) => (
                <TableRow key={t.id}>
                  <TableCell className="font-medium">{t.name}</TableCell>
                  <TableCell className="font-mono text-xs">{t.prefix}…</TableCell>
                  <TableCell>{tokenState(t)}</TableCell>
                  <TableCell className="text-right tabular-nums">
                    {t.uses}
                    {t.max_uses != null && <span className="text-muted-foreground"> / {t.max_uses}</span>}
                  </TableCell>
                  <TableCell className="text-muted-foreground">{t.expires_at ? dateTime(t.expires_at) : "Never"}</TableCell>
                  <TableCell className="text-muted-foreground">
                    {dateTime(t.created_at)}
                    {t.created_by && <div className="text-xs">by {t.created_by}</div>}
                  </TableCell>
                  <TableCell className="text-right">
                    {canWrite && (
                      <div className="flex justify-end gap-1">
                        <Button variant="outline" size="sm" onClick={() => update.mutate({ t, enabled: !t.enabled })}>
                          {t.enabled ? "Disable" : "Enable"}
                        </Button>
                        <Button
                          variant="ghost"
                          size="sm"
                          onClick={async () => {
                            if (
                              await ask({
                                title: `Delete "${t.name}"?`,
                                body: "Machines already registered with it keep working. New installations with this token fail.",
                                action: "Delete token",
                                destructive: true,
                              })
                            )
                              remove.mutate(t)
                          }}
                        >
                          Delete
                        </Button>
                      </div>
                    )}
                  </TableCell>
                </TableRow>
              ))}
            </TableBody>
          </Table>
        </div>
      )}
      <CreateTokenDialog open={creating} onOpenChange={setCreating} onCreated={setCreated} />
      <RevealTokenDialog created={created} onClose={() => setCreated(null)} />
      {confirmDialog}
    </Page>
  )
}

function CreateTokenDialog({
  open,
  onOpenChange,
  onCreated,
}: {
  open: boolean
  onOpenChange: (o: boolean) => void
  onCreated: (c: Schemas["CreatedEnrollmentToken"]) => void
}) {
  const qc = useQueryClient()
  const [name, setName] = useState("")
  const [maxUses, setMaxUses] = useState("")
  const [days, setDays] = useState("30")
  const create = useMutation({
    mutationFn: () =>
      call(
        api.POST("/enrollment-tokens", {
          body: {
            name,
            max_uses: maxUses ? Number(maxUses) : null,
            expires_at: days ? new Date(Date.now() + Number(days) * 86400_000).toISOString() : null,
          },
        }),
      ),
    onSuccess: (c) => {
      qc.invalidateQueries({ queryKey: ["tokens"] })
      onOpenChange(false)
      setName("")
      setMaxUses("")
      onCreated(c)
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
  return (
    <Dialog open={open} onOpenChange={onOpenChange}>
      <DialogContent>
        <DialogHeader>
          <DialogTitle>Create enrollment token</DialogTitle>
          <DialogDescription>The token is shown once after you create it.</DialogDescription>
        </DialogHeader>
        <form
          id="create-token"
          className="grid gap-4 sm:grid-cols-2"
          onSubmit={(e) => {
            e.preventDefault()
            create.mutate()
          }}
        >
          <div className="space-y-1.5 sm:col-span-2">
            <Label htmlFor="t-name">Name</Label>
            <Input id="t-name" required placeholder="Office laptops 2026" value={name} onChange={(e) => setName(e.target.value)} autoFocus />
          </div>
          <div className="space-y-1.5">
            <Label htmlFor="t-uses">Maximum machines</Label>
            <Input id="t-uses" type="number" min={1} placeholder="No limit" value={maxUses} onChange={(e) => setMaxUses(e.target.value)} />
          </div>
          <div className="space-y-1.5">
            <Label htmlFor="t-days">Valid for (days)</Label>
            <Input id="t-days" type="number" min={1} placeholder="No expiry" value={days} onChange={(e) => setDays(e.target.value)} />
          </div>
        </form>
        <DialogFooter>
          <Button variant="outline" onClick={() => onOpenChange(false)}>
            Cancel
          </Button>
          <Button type="submit" form="create-token" disabled={create.isPending}>
            Create token
          </Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  )
}

function RevealTokenDialog({ created, onClose }: { created: Schemas["CreatedEnrollmentToken"] | null; onClose: () => void }) {
  const endpoint = `${window.location.origin}/api/v1`
  const command = created
    ? `msiexec /i DoubleCheck.msi /qn SERVER_ENDPOINT="${endpoint}" ENROLLMENT_TOKEN="${created.secret}"`
    : ""
  return (
    <Dialog open={!!created} onOpenChange={(o) => !o && onClose()}>
      <DialogContent className="sm:max-w-2xl">
        <DialogHeader>
          <DialogTitle>Token "{created?.token.name}" created</DialogTitle>
          <DialogDescription>Copy it now. For security, DoubleCheck only stores a hash and cannot show it again.</DialogDescription>
        </DialogHeader>
        {created && (
          <div className="space-y-5 py-1">
            <CopyValue value={created.secret} reveal />
            <Section title="Install the client with this token" className="mb-0">
              <CopyValue value={command} />
            </Section>
          </div>
        )}
        <DialogFooter>
          <Button onClick={onClose}>I copied the token</Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  )
}
