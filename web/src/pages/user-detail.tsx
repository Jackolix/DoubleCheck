import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { ArrowLeft, KeyRound, MoreHorizontal, Plus, Star, Trash2, Unlock } from "lucide-react"
import { useState, type ReactNode } from "react"
import { Link, useNavigate, useParams } from "react-router"
import { toast } from "sonner"

import { api, call, errorMessage, type Method, type Schemas } from "@/api/client"
import { ActivityList } from "@/components/activity"
import { CopyValue, Empty, ErrorNote, Facts, LoadingRows, Page, Section, Tag } from "@/components/common"
import { useConfirm } from "@/components/confirm"
import { EnrollDialog } from "@/components/enroll-dialog"
import { MoveMethodsDialog } from "@/components/move-methods-dialog"
import { Button } from "@/components/ui/button"
import { Dialog, DialogContent, DialogDescription, DialogFooter, DialogHeader, DialogTitle } from "@/components/ui/dialog"
import {
  DropdownMenu,
  DropdownMenuContent,
  DropdownMenuItem,
  DropdownMenuSeparator,
  DropdownMenuTrigger,
} from "@/components/ui/dropdown-menu"
import { Switch } from "@/components/ui/switch"
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from "@/components/ui/table"
import { accountTypeName, dateTime, methodTypeName, relative, userKey } from "@/lib/format"
import { useRole } from "@/lib/session"
import { UserState } from "./users"

export function UserDetailPage() {
  const { id = "" } = useParams()
  const qc = useQueryClient()
  const navigate = useNavigate()
  const { canWrite } = useRole()
  const [ask, confirmDialog] = useConfirm()
  const [enrolling, setEnrolling] = useState(false)
  const [moving, setMoving] = useState(false)
  const [code, setCode] = useState<Schemas["EnrollmentCode"] | null>(null)

  const user = useQuery({
    queryKey: ["user", id],
    queryFn: () => call(api.GET("/users/{userId}", { params: { path: { userId: id } } })),
  })
  const activity = useQuery({
    queryKey: ["audit", { user_id: id }],
    queryFn: () => call(api.GET("/audit-events", { params: { query: { user_id: id, page_size: 15 } } })),
  })

  const refresh = () => {
    qc.invalidateQueries({ queryKey: ["user", id] })
    qc.invalidateQueries({ queryKey: ["users"] })
    qc.invalidateQueries({ queryKey: ["audit"] })
  }
  const onError = (e: unknown) => toast.error(errorMessage(e))

  const update = useMutation({
    mutationFn: (body: Schemas["UpdateUserRequest"]) => call(api.PATCH("/users/{userId}", { params: { path: { userId: id } }, body })),
    onSuccess: refresh,
    onError,
  })
  const unlock = useMutation({
    mutationFn: () => call(api.POST("/users/{userId}/unlock", { params: { path: { userId: id } } })),
    onSuccess: () => {
      toast.success("Unlocked")
      refresh()
    },
    onError,
  })
  const issueCode = useMutation({
    mutationFn: () => call(api.POST("/users/{userId}/enrollment-code", { params: { path: { userId: id } } })),
    onSuccess: setCode,
    onError,
  })
  const remove = useMutation({
    mutationFn: () => call(api.DELETE("/users/{userId}", { params: { path: { userId: id } } })),
    onSuccess: () => {
      qc.invalidateQueries({ queryKey: ["users"] })
      navigate("/users")
    },
    onError,
  })
  const updateMethod = useMutation({
    mutationFn: ({ m, body }: { m: Method; body: Schemas["UpdateMethodRequest"] }) =>
      call(api.PATCH("/users/{userId}/methods/{methodId}", { params: { path: { userId: id, methodId: m.id } }, body })),
    onSuccess: refresh,
    onError,
  })
  const removeMethod = useMutation({
    mutationFn: (m: Method) => call(api.DELETE("/users/{userId}/methods/{methodId}", { params: { path: { userId: id, methodId: m.id } } })),
    onSuccess: refresh,
    onError,
  })
  const revokeGrant = useMutation({
    mutationFn: (grantId: string) =>
      call(api.DELETE("/users/{userId}/offline-grants/{grantId}", { params: { path: { userId: id, grantId } } })),
    onSuccess: () => {
      toast.success("Offline sign-in revoked. The machine deletes its copy the next time it is online.")
      refresh()
    },
    onError,
  })

  const back = (
    <Button asChild variant="ghost" size="sm" className="-ml-2">
      <Link to="/users">
        <ArrowLeft className="size-4" /> Users
      </Link>
    </Button>
  )
  if (user.isPending) return <Page title="User" back={back}><LoadingRows /></Page>
  if (user.error) return <Page title="User" back={back}><ErrorNote error={user.error} /></Page>
  const u = user.data
  const key = userKey(u)
  const activeGrants = u.offline_grants.filter((g) => !g.revoked_at)

  return (
    <Page
      back={back}
      title={key}
      description={
        <span className="flex flex-wrap items-center gap-2">
          <UserState u={u} />
          {u.display_name && <span>{u.display_name}</span>}
          {u.email && <span>{u.email}</span>}
        </span>
      }
      actions={
        canWrite && (
          <>
            {u.locked_until && (
              <Button onClick={() => unlock.mutate()} disabled={unlock.isPending}>
                <Unlock className="size-4" /> Unlock
              </Button>
            )}
            <Button variant="outline" onClick={() => issueCode.mutate()} disabled={issueCode.isPending}>
              <KeyRound className="size-4" /> Enrollment code
            </Button>
            <DropdownMenu>
              <DropdownMenuTrigger asChild>
                <Button variant="outline" size="icon" aria-label="More actions">
                  <MoreHorizontal className="size-4" />
                </Button>
              </DropdownMenuTrigger>
              <DropdownMenuContent align="end">
                <DropdownMenuItem onSelect={() => update.mutate({ enabled: !u.enabled })}>
                  {u.enabled ? "Disable sign-in" : "Enable sign-in"}
                </DropdownMenuItem>
                <DropdownMenuItem
                  onSelect={async () => {
                    if (
                      u.mfa_exempt ||
                      (await ask({
                        title: `Exempt ${key}?`,
                        body: "This account will sign in to Windows with the password only. Use this for break-glass accounts.",
                        action: "Exempt account",
                      }))
                    )
                      update.mutate({ mfa_exempt: !u.mfa_exempt })
                  }}
                >
                  {u.mfa_exempt ? "Require the second factor" : "Exempt from the second factor"}
                </DropdownMenuItem>
                {u.methods.length > 0 && (
                  <DropdownMenuItem onSelect={() => setMoving(true)}>Move second factors to another user</DropdownMenuItem>
                )}
                <DropdownMenuSeparator />
                <DropdownMenuItem
                  variant="destructive"
                  onSelect={async () => {
                    if (
                      await ask({
                        title: `Delete ${key}?`,
                        body: "Its second factors and offline sign-ins are removed. If the account signs in again, it has to enroll again.",
                        action: "Delete user",
                        destructive: true,
                      })
                    )
                      remove.mutate()
                  }}
                >
                  <Trash2 className="size-4" /> Delete user
                </DropdownMenuItem>
              </DropdownMenuContent>
            </DropdownMenu>
          </>
        )
      }
    >
      <Section
        title="Second factors"
        description="The primary one is asked for first at the Windows sign-in."
        actions={
          canWrite && (
            <Button variant="outline" size="sm" onClick={() => setEnrolling(true)}>
              <Plus className="size-4" /> Add
            </Button>
          )
        }
      >
        {u.methods.length === 0 ? (
          <Empty title="No second factor yet">
            {key} will be asked to enroll one at the next Windows sign-in, if self-enrollment is on.
          </Empty>
        ) : (
          <div className="overflow-x-auto rounded-lg border bg-card">
            <Table>
              <TableHeader>
                <TableRow>
                  <TableHead>Name</TableHead>
                  <TableHead>Type</TableHead>
                  <TableHead>Status</TableHead>
                  <TableHead>Offline sign-in</TableHead>
                  <TableHead>Last used</TableHead>
                  <TableHead className="w-10" />
                </TableRow>
              </TableHeader>
              <TableBody>
                {u.methods.map((m) => (
                  <TableRow key={m.id}>
                    <TableCell className="font-medium">
                      <span className="inline-flex items-center gap-1.5">
                        {m.name}
                        {m.primary && (
                          <Tag tone="brass">
                            <Star className="size-3" /> Primary
                          </Tag>
                        )}
                      </span>
                    </TableCell>
                    <TableCell className="text-muted-foreground">
                      {methodTypeName(m.type)}
                      {m.yubikey_public_id && <span className="ml-1 font-mono text-xs">{m.yubikey_public_id}</span>}
                    </TableCell>
                    <TableCell>{m.status === "active" ? <Tag tone="ok">Active</Tag> : <Tag>Disabled</Tag>}</TableCell>
                    <TableCell>
                      {m.type === "totp" || m.type === "yubikey_totp" ? (
                        <Switch
                          checked={m.allow_offline}
                          disabled={!canWrite}
                          onCheckedChange={(v) => updateMethod.mutate({ m, body: { allow_offline: v } })}
                          aria-label={`Allow offline sign-in with ${m.name}`}
                        />
                      ) : (
                        <span className="text-muted-foreground">Not available</span>
                      )}
                    </TableCell>
                    <TableCell className="text-muted-foreground">{relative(m.last_used_at)}</TableCell>
                    <TableCell>
                      {canWrite && (
                        <DropdownMenu>
                          <DropdownMenuTrigger asChild>
                            <Button variant="ghost" size="icon" className="size-8" aria-label={`Actions for ${m.name}`}>
                              <MoreHorizontal className="size-4" />
                            </Button>
                          </DropdownMenuTrigger>
                          <DropdownMenuContent align="end">
                            {!m.primary && m.status === "active" && (
                              <DropdownMenuItem onSelect={() => updateMethod.mutate({ m, body: { primary: true } })}>Make primary</DropdownMenuItem>
                            )}
                            <DropdownMenuItem onSelect={() => updateMethod.mutate({ m, body: { enabled: m.status !== "active" } })}>
                              {m.status === "active" ? "Disable" : "Enable"}
                            </DropdownMenuItem>
                            <DropdownMenuSeparator />
                            <DropdownMenuItem
                              variant="destructive"
                              onSelect={async () => {
                                if (
                                  await ask({
                                    title: `Remove ${m.name}?`,
                                    body: "Codes from this device will no longer be accepted.",
                                    action: "Remove",
                                    destructive: true,
                                  })
                                )
                                  removeMethod.mutate(m)
                              }}
                            >
                              Remove
                            </DropdownMenuItem>
                          </DropdownMenuContent>
                        </DropdownMenu>
                      )}
                    </TableCell>
                  </TableRow>
                ))}
              </TableBody>
            </Table>
          </div>
        )}
      </Section>

      <Section
        title="Offline sign-in"
        description="Machines that hold this user's secret and can check codes without reaching the server."
      >
        {u.offline_grants.length === 0 ? (
          <p className="text-muted-foreground">No machine can check this user's codes offline.</p>
        ) : (
          <div className="overflow-x-auto rounded-lg border bg-card">
            <Table>
              <TableHeader>
                <TableRow>
                  <TableHead>Machine</TableHead>
                  <TableHead>Protected by</TableHead>
                  <TableHead>Since</TableHead>
                  <TableHead>Status</TableHead>
                  <TableHead className="w-24" />
                </TableRow>
              </TableHeader>
              <TableBody>
                {u.offline_grants.map((g) => (
                  <TableRow key={g.id}>
                    <TableCell>
                      <Link to={`/machines/${g.machine_id}`} className="font-medium hover:underline">
                        {g.machine_hostname}
                      </Link>
                    </TableCell>
                    <TableCell className="text-muted-foreground">{g.tpm_protected ? "TPM" : "Windows data protection"}</TableCell>
                    <TableCell className="text-muted-foreground">{dateTime(g.granted_at)}</TableCell>
                    <TableCell>{g.revoked_at ? <Tag>Revoked</Tag> : <Tag tone="ok">Active</Tag>}</TableCell>
                    <TableCell className="text-right">
                      {!g.revoked_at && canWrite && (
                        <Button variant="outline" size="sm" onClick={() => revokeGrant.mutate(g.id)}>
                          Revoke
                        </Button>
                      )}
                    </TableCell>
                  </TableRow>
                ))}
              </TableBody>
            </Table>
          </div>
        )}
        {activeGrants.length > 0 && !u.enabled && (
          <p className="mt-2 text-muted-foreground">Offline grants are revoked automatically while the user is disabled.</p>
        )}
      </Section>

      <Section title="Details">
        <Facts
          items={[
            ["Windows account", <span className="font-mono">{key}</span>],
            ["Account type", accountTypeName(u)],
            [
              "Policy",
              <>
                <Link to="/policies" className="hover:underline">
                  {u.policy.name}
                </Link>
                {u.machine_policies.length > 0 && (
                  <span className="block text-xs text-muted-foreground">
                    On the machines they name: {u.machine_policies.map((p) => p.name).join(", ")}
                  </span>
                )}
              </>,
            ],
            ...(u.sid ? ([["SID", <span className="font-mono break-all">{u.sid}</span>]] as [string, ReactNode][]) : []),
            ...(u.entra_sid
              ? ([["Entra ID SID", <span className="font-mono break-all">{u.entra_sid}</span>]] as [string, ReactNode][])
              : []),
            ["Added", `${dateTime(u.created_at)} (${u.source === "workstation" ? "first sign-in" : u.source})`],
            ["Last sign-in", relative(u.last_login_at)],
            ["Failed codes in a row", u.failed_attempts],
            ...(u.locked_until ? ([["Locked until", dateTime(u.locked_until)]] as [string, string][]) : []),
          ]}
        />
      </Section>

      <Section title="Activity">
        {activity.data?.items.length ? (
          <ActivityList events={activity.data.items} hideUser />
        ) : (
          <p className="text-muted-foreground">No activity yet.</p>
        )}
      </Section>

      <EnrollDialog userId={id} open={enrolling} onOpenChange={setEnrolling} />
      <MoveMethodsDialog from={u} open={moving} onOpenChange={setMoving} />
      <Dialog open={!!code} onOpenChange={(o) => !o && setCode(null)}>
        <DialogContent>
          <DialogHeader>
            <DialogTitle>Enrollment code for {key}</DialogTitle>
            <DialogDescription>
              Give this code to the user. At the next Windows sign-in they can add a new second factor with it, for example
              after losing their phone. It works once and expires {code && dateTime(code.expires_at)}.
            </DialogDescription>
          </DialogHeader>
          {code && (
            <div className="py-2">
              <CopyValue value={code.code} reveal />
            </div>
          )}
          <DialogFooter>
            <Button onClick={() => setCode(null)}>Done</Button>
          </DialogFooter>
        </DialogContent>
      </Dialog>
      {confirmDialog}
    </Page>
  )
}
