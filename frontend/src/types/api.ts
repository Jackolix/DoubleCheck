export interface User {
  id: string;
  username: string;
  domain: string;
  display_name?: string;
  is_enabled: boolean;
  require_2fa: boolean;
  max_failed_attempts: number;
  lockout_duration_minutes: number;
  locked_until?: string;
  created_at: string;
  updated_at: string;
}

export interface Machine {
  id: string;
  machine_guid: string;
  hostname: string;
  ip_address?: string;
  os_version?: string;
  credential_provider_version?: string;
  is_enabled: boolean;
  registration_method: string;
  last_seen?: string;
  created_at: string;
  updated_at: string;
}

export interface MethodInfo {
  id: string;
  type: string;
  name: string;
  is_primary: boolean;
}

export interface UserStatusResponse {
  success: boolean;
  user_id?: string;
  user_exists: boolean;
  twofa_enabled: boolean;
  has_registered_method: boolean;
  available_methods?: MethodInfo[];
  require_setup: boolean;
  is_locked: boolean;
  locked_until?: string;
}

export interface TOTPSetupResponse {
  success: boolean;
  error?: string;
  message?: string;
  setup_token?: string;
  secret?: string;
  qr_code_uri?: string;
  qr_code_image?: string;
  backup_codes?: string[];
  expires_at?: string;
  method_id?: string;
}

export interface OTPValidationRequest {
  username: string;
  domain: string;
  otp_code: string;
  method_type: string;
  machine_guid: string;
  session_id?: string;
  ip_address?: string;
  user_agent?: string;
}

export interface OTPValidationResponse {
  success: boolean;
  error?: string;
  message?: string;
  user_id?: string;
  remaining_attempts?: number;
  lockout_in_seconds: number;
  locked_until?: string;
  lockout_remaining_seconds?: number;
}

export interface MachineRegistrationRequest {
  machine_guid: string;
  hostname: string;
  ip_address?: string;
  os_version?: string;
  credential_provider_version?: string;
}

export interface MachineRegistrationResponse {
  success: boolean;
  error?: string;
  message?: string;
  client_secret?: string;
  secret_expires_at?: string;
  machine_id?: string;
  token_remaining_uses?: number;
  server_config?: Record<string, any>;
}

export interface DashboardStats {
  total_users: number;
  active_users: number;
  total_machines: number;
  active_machines: number;
  totp_setups_today: number;
  auth_attempts_today: number;
  failed_attempts_today: number;
  locked_accounts: number;
}

export interface AuthAttempt {
  id: string;
  user_id?: string;
  machine_id?: string;
  attempt_type: string;
  method_used?: string;
  success: boolean;
  failure_reason?: string;
  ip_address?: string;
  user_agent?: string;
  timestamp: string;
}

export interface ApiError {
  message: string;
  status: number;
}