import createClient from "openapi-fetch"

import type { components, paths } from "./schema"

export type Schemas = components["schemas"]
export type User = Schemas["User"]
export type UserDetail = Schemas["UserDetail"]
export type Method = Schemas["Method"]
export type Machine = Schemas["Machine"]
export type EnrollmentToken = Schemas["EnrollmentToken"]
export type AuditEvent = Schemas["AuditEvent"]
export type Settings = Schemas["Settings"]
export type Policy = Schemas["Policy"]
export type Admin = Schemas["Admin"]
export type Me = Schemas["Me"]
export type Meta = Schemas["Meta"]
export type DirectoryConfig = Schemas["DirectoryConfig"]
export type DirectoryConfigInput = Schemas["DirectoryConfigInput"]
export type DirectoryRun = Schemas["DirectoryRun"]
export type TenantSummary = Schemas["TenantSummary"]
export type MethodType = Schemas["MethodType"]

/** The REST client. The session cookie is sent automatically; the header
 * is required by the server for every state-changing request. */
export const api = createClient<paths>({
  baseUrl: "/api/v1",
  credentials: "same-origin",
  headers: { "X-Requested-With": "doublecheck" },
})

export class ApiError extends Error {
  status: number
  code: string
  constructor(status: number, code: string, message: string) {
    super(message)
    this.status = status
    this.code = code
  }
}

type Result<T> = { data?: T; error?: unknown; response: Response }

/** Awaits an openapi-fetch call and throws ApiError for non-2xx responses. */
export async function call<T>(request: Promise<Result<T>>): Promise<T> {
  let res: Result<T>
  try {
    res = await request
  } catch {
    throw new ApiError(0, "network", "The server cannot be reached. Check your connection and try again.")
  }
  if (!res.response.ok) {
    const body = res.error as { error?: { code?: string; message?: string } } | undefined
    throw new ApiError(
      res.response.status,
      body?.error?.code ?? "error",
      body?.error?.message ?? `The server answered ${res.response.status} ${res.response.statusText}.`,
    )
  }
  return res.data as T
}

export function errorMessage(e: unknown): string {
  if (e instanceof ApiError || e instanceof Error) return e.message
  return "Something went wrong."
}
