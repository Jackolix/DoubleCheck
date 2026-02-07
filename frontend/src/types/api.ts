export interface User {
  id: string;
  username: string;
  domain?: string;
  display_name?: string;
  email?: string;
  user_sid?: string;
  is_enabled: boolean;
  require_2fa: boolean;
  allow_local_secret_storage?: boolean;
  locked_until?: string;
  created_at: string;
  updated_at: string;
  sync_source?: 'manual' | 'ldap' | 'entra';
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

// AD Sync related interfaces
export interface ADSyncConfig {
  enabled: boolean;
  sync_mode: 'ldap' | 'entra';
  schedule?: string;
  default_org?: string;
  
  // LDAP settings
  ldap_server?: string;
  ldap_port?: number;
  ldap_base_dn?: string;
  ldap_bind_user?: string;
  ldap_bind_pass?: string;
  ldap_filter?: string;
  ldap_tls_skip_verify?: boolean;
  
  // Entra ID settings
  entra_tenant_id?: string;
  entra_client_id?: string;
  entra_client_secret?: string;
  entra_filter?: string;
  entra_group_id?: string;
  entra_group_name?: string;
  
  // Attribute mappings
  attribute_map: {
    username: string;
    domain?: string;
    display_name: string;
    email: string;
    user_sid: string;
    department?: string;
    title?: string;
  };
}

export interface ADSyncJob {
  job_id: string;
  sync_mode: 'ldap' | 'entra';
  status: 'running' | 'completed' | 'failed';
  started_at: string;
  completed_at?: string;
  duration_seconds?: number;
  users_found: number;
  users_created: number;
  users_updated: number;
  errors_count: number;
  error_details?: string[];
}

export interface ADSyncStats {
  period_days: number;
  total_jobs: number;
  successful_jobs: number;
  failed_jobs: number;
  total_users_found: number;
  total_created: number;
  total_updated: number;
  last_sync_at?: string;
  last_sync_status?: string;
}

export interface ConnectionTestResult {
  success: boolean;
  connected: boolean;
  error?: string;
  message: string;
  tested_at: string;
}

export interface SyncResult {
  success: boolean;
  message: string;
  job_id: string;
}

export interface EntraGroup {
  id: string;
  displayName: string;
  description?: string;
  groupTypes: string[];
  mailEnabled: boolean;
  securityEnabled: boolean;
}

export interface EntraGroupsResponse {
  success: boolean;
  groups: EntraGroup[];
  count: number;
}

// 2FA Management types
export interface TwoFAMethod {
  id: string;
  method_type: string;
  name: string;
  is_primary: boolean;
  is_enabled: boolean;
  allow_offline_cache?: boolean;
  allow_local_secret_storage?: boolean;
  created_at: string;
  updated_at: string;
}

export interface User2FAMethodsResponse {
  success: boolean;
  methods: TwoFAMethod[];
}

export interface User2FAMethodActionResponse {
  success: boolean;
  message: string;
}