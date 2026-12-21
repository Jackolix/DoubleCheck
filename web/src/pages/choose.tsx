import { Building2, ChevronRight } from "lucide-react"

import { Empty, Page, Tag } from "@/components/common"
import { Button } from "@/components/ui/button"
import { useMe, useOpenTenant } from "@/lib/session"

const roleNames: Record<string, string> = { owner: "Owner", admin: "Administrator", viewer: "Viewer" }

/** The tenants an administrator may open, when none is open (multi mode). */
export function ChooseTenantPage() {
  const me = useMe()
  const open = useOpenTenant()
  const tenants = me.data?.tenants ?? []
  return (
    <Page title="Tenants" description="Open the organization you want to work on. You can switch at any time with its name at the top left.">
      {tenants.length === 0 ? (
        <Empty
          title="No tenant yet"
          action={
            <Button variant="outline" onClick={() => me.refetch()} disabled={me.isFetching}>
              Check again
            </Button>
          }
        >
          Your account does not manage an organization yet. A platform administrator or the owner of an organization can
          give you access.
        </Empty>
      ) : (
        <ul className="grid max-w-3xl gap-3">
          {tenants.map((t) => (
            <li key={t.tenant_id}>
              <button
                className="flex w-full items-center gap-4 rounded-lg border bg-card px-5 py-4 text-left transition-colors hover:bg-accent focus-visible:outline-brass disabled:pointer-events-none disabled:opacity-60"
                disabled={!t.enabled || open.isPending}
                onClick={() => open.mutate(t.tenant_id)}
              >
                <Building2 className="size-5 shrink-0 text-muted-foreground" />
                <span className="min-w-0 flex-1">
                  <span className="block truncate font-medium">{t.name}</span>
                  <span className="block text-sm text-muted-foreground">{roleNames[t.role] ?? t.role}</span>
                </span>
                {t.enabled ? <ChevronRight className="size-4 text-muted-foreground" /> : <Tag tone="fail">Suspended</Tag>}
              </button>
            </li>
          ))}
        </ul>
      )}
    </Page>
  )
}
