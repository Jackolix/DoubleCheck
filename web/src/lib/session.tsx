import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query"
import { Loader2 } from "lucide-react"
import type { ReactNode } from "react"
import { Navigate, useLocation, useNavigate } from "react-router"
import { toast } from "sonner"

import { ApiError, api, call, errorMessage, type Me, type Meta } from "@/api/client"

export function useMeta() {
  return useQuery({
    queryKey: ["meta"],
    queryFn: () => call<Meta>(api.GET("/meta")),
    staleTime: 60_000,
  })
}

/** The signed-in admin, or null when signed out. */
export function useMe() {
  return useQuery({
    queryKey: ["me"],
    queryFn: async () => {
      try {
        return await call<Me>(api.GET("/auth/me"))
      } catch (e) {
        if (e instanceof ApiError && e.status === 401) return null
        throw e
      }
    },
    staleTime: 5 * 60_000,
  })
}

/** Role helpers for the signed-in admin, in the tenant the console shows. */
export function useRole() {
  const { data: me } = useMe()
  const role = me?.role
  return {
    role,
    canWrite: role === "owner" || role === "admin" || role === "platform_admin",
    isOwner: role === "owner",
    /** A platform administrator (multi mode), whichever tenant is open. */
    isPlatform: me?.admin.role === "platform_admin",
    mode: me?.mode,
  }
}

/** Where a signed-in admin starts: the open tenant, the platform pages, or
 * the choice of a tenant. */
export function homeFor(me: Me) {
  if (me.tenant.kind !== "platform") return "/"
  return me.admin.role === "platform_admin" ? "/platform" : "/choose"
}

/** Opens a tenant (or none) and starts over there, with no data of the
 * tenant shown before left in the cache. */
export function useOpenTenant() {
  const qc = useQueryClient()
  const navigate = useNavigate()
  return useMutation({
    mutationFn: (tenantId: string | null) => call<Me>(api.PUT("/auth/tenant", { body: { tenant_id: tenantId } })),
    onSuccess: (me) => {
      qc.removeQueries({ predicate: (q) => q.queryKey[0] !== "me" && q.queryKey[0] !== "meta" })
      qc.setQueryData(["me"], me)
      navigate(homeFor(me))
    },
    onError: (e) => toast.error(errorMessage(e)),
  })
}

export function useSignedOut() {
  const qc = useQueryClient()
  return () => {
    qc.setQueryData(["me"], null)
    qc.removeQueries({ predicate: (q) => q.queryKey[0] !== "me" && q.queryKey[0] !== "meta" })
  }
}

export function FullPageSpinner() {
  return (
    <div className="grid min-h-svh place-items-center text-muted-foreground" role="status">
      <Loader2 className="size-6 animate-spin" aria-label="Loading" />
    </div>
  )
}

/** Renders children only for a signed-in admin who may see them: the
 * platform pages for platform administrators, tenant pages while a tenant is
 * open, and the choice of a tenant for anyone ("account"). */
export function RequireAuth({ platform, account, children }: { platform?: boolean; account?: boolean; children: ReactNode }) {
  const meta = useMeta()
  const me = useMe()
  const location = useLocation()
  if (meta.isPending || me.isPending) return <FullPageSpinner />
  if (meta.data?.setup_required) return <Navigate to="/setup" replace />
  if (!me.data) {
    const next = location.pathname + location.search
    return <Navigate to={`/login${next !== "/" ? `?next=${encodeURIComponent(next)}` : ""}`} replace />
  }
  const isPlatform = me.data.admin.role === "platform_admin"
  const inTenant = me.data.tenant.kind !== "platform"
  if (platform && !isPlatform) return <Navigate to={homeFor(me.data)} replace />
  if (!platform && !account && !inTenant) return <Navigate to={homeFor(me.data)} replace />
  return <>{children}</>
}
