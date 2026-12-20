import { useQuery } from "@tanstack/react-query"

import { api, call } from "@/api/client"

export const checkLabel = "Tell me when a new server version is available"
export const checkHint =
  "The server asks GitHub (api.github.com) once a day. It sends nothing about this installation, and never updates itself."

export function useServerUpdate(enabled = true) {
  return useQuery({ queryKey: ["server-update"], queryFn: () => call(api.GET("/server-update")), enabled })
}

/** Shown when a newer release than this server exists. Without one, or when
 * that is not known, there is nothing to see: also no error. */
export function ServerUpdateNotice({ enabled }: { enabled?: boolean }) {
  const { data } = useServerUpdate(enabled)
  if (!data?.available) return null
  return (
    <p className="mb-8 rounded-lg border border-brass/50 bg-brass-soft px-5 py-3">
      <span className="font-semibold">DoubleCheck {data.available.version} is available.</span> This server runs {data.version}.{" "}
      <a
        href={data.available.release_notes_url}
        target="_blank"
        rel="noreferrer"
        className="underline underline-offset-2"
      >
        Release notes
      </a>
    </p>
  )
}
