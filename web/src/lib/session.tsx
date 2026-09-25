import { useQuery, useQueryClient } from "@tanstack/react-query"
import { Loader2 } from "lucide-react"
import type { ReactNode } from "react"
import { Navigate, useLocation } from "react-router"

import { ApiError, api, call, type Me, type Meta } from "@/api/client"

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

/** Role helpers for the signed-in admin. */
export function useRole() {
  const { data: me } = useMe()
  const role = me?.admin.role
  return {
    role,
    canWrite: role === "owner" || role === "admin" || role === "platform_admin",
    isOwner: role === "owner",
    isPlatform: role === "platform_admin",
    mode: me?.mode,
  }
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

/** Renders children only for a signed-in admin of the right kind. */
export function RequireAuth({ platform, children }: { platform?: boolean; children: ReactNode }) {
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
  if (platform && !isPlatform) return <Navigate to="/" replace />
  if (!platform && isPlatform) return <Navigate to="/platform" replace />
  return <>{children}</>
}
