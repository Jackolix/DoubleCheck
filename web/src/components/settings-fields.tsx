import type { ReactNode } from "react"

import { Input } from "@/components/ui/input"
import { RadioGroup, RadioGroupItem } from "@/components/ui/radio-group"
import { Switch } from "@/components/ui/switch"

/** A switch with a label and an optional explanation. */
export function Toggle({
  label,
  hint,
  checked,
  disabled,
  onChange,
}: {
  label: string
  hint?: string
  checked: boolean
  disabled?: boolean
  onChange: (v: boolean) => void
}) {
  return (
    <label className="flex items-start justify-between gap-6">
      <span>
        {label}
        {hint && <span className="block text-xs text-muted-foreground">{hint}</span>}
      </span>
      <Switch checked={checked} disabled={disabled} onCheckedChange={onChange} />
    </label>
  )
}

/** A number with its unit, labelled on the left. */
export function NumberField({
  id,
  label,
  suffix,
  value,
  min,
  max,
  disabled,
  onChange,
}: {
  id: string
  label: string
  suffix: string
  value: number
  min: number
  max: number
  disabled?: boolean
  onChange: (v: number) => void
}) {
  return (
    <div className="flex items-center justify-between gap-6">
      <label htmlFor={id}>{label}</label>
      <span className="flex items-center gap-2">
        <Input
          id={id}
          type="number"
          min={min}
          max={max}
          disabled={disabled}
          value={value}
          onChange={(e) => onChange(Number(e.target.value))}
          className="w-24 bg-card text-right tabular-nums"
        />
        <span className="w-16 text-muted-foreground">{suffix}</span>
      </span>
    </div>
  )
}

/** One of a few options, each with an explanation. `extra` is shown under the selected option. */
export function Choice<T extends string>({
  value,
  options,
  disabled,
  onChange,
  extra,
}: {
  value: T
  options: readonly (readonly [T, string, string])[]
  disabled?: boolean
  onChange: (v: T) => void
  extra?: Partial<Record<T, ReactNode>>
}) {
  return (
    <RadioGroup value={value} onValueChange={(v) => onChange(v as T)} className="gap-3" disabled={disabled}>
      {options.map(([v, label, hint]) => (
        <div key={v}>
          <label className="flex items-start gap-3">
            <RadioGroupItem value={v} className="mt-0.5" />
            <span>
              {label}
              <span className="block text-xs text-muted-foreground">{hint}</span>
            </span>
          </label>
          {value === v && extra?.[v] && <div className="mt-2 ml-7">{extra[v]}</div>}
        </div>
      ))}
    </RadioGroup>
  )
}
