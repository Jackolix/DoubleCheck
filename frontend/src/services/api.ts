import axios from 'axios';
import type {
  User,
  Machine,
  UserStatusResponse,
  TOTPSetupResponse,
  OTPValidationRequest,
  OTPValidationResponse,
  MachineRegistrationRequest,
  MachineRegistrationResponse,
  DashboardStats,
  ADSyncConfig,
  ADSyncJob,
  ADSyncStats,
  ConnectionTestResult,
  SyncResult,
  EntraGroupsResponse
} from '../types/api';

const API_BASE_URL = import.meta.env.VITE_API_BASE_URL || '/api/v1';

const api = axios.create({
  baseURL: API_BASE_URL,
  headers: {
    'Content-Type': 'application/json',
  },
});

// Add request interceptor to include auth headers
api.interceptors.request.use((config) => {
  // Get admin token for admin endpoints
  const adminToken = localStorage.getItem('admin-token');
  // Get machine credentials for machine-based endpoints
  const machineToken = localStorage.getItem('machine-token');
  const machineGuid = localStorage.getItem('machine-guid');
  
  // For admin endpoints, use admin token
  if (config.url?.includes('/admin/') || config.url?.includes('/users') || config.url?.includes('/machines') || config.url?.includes('/ad-sync')) {
    if (adminToken) {
      config.headers.Authorization = `Bearer ${adminToken}`;
    }
  } 
  // For machine endpoints, use machine credentials
  else if (machineToken && machineGuid) {
    config.headers.Authorization = `Bearer ${machineToken}`;
    config.headers['X-Machine-GUID'] = machineGuid;
  }
  
  return config;
});

// Add response interceptor to handle errors
api.interceptors.response.use(
  (response) => response,
  (error) => {
    if (error.response?.status === 401) {
      // Handle unauthorized access - clear all auth tokens
      localStorage.removeItem('admin-token');
      localStorage.removeItem('machine-token');
      localStorage.removeItem('machine-guid');
      localStorage.removeItem('auth-storage');
      
      // Reload page to reset auth state
      window.location.reload();
    }
    return Promise.reject(error);
  }
);

// Mock data generators for development
const generateMockUsers = (count: number = 50): User[] => {
  const domains = ['company.com', 'corp.local', 'enterprise.net'];
  const users: User[] = [];
  
  for (let i = 1; i <= count; i++) {
    users.push({
      id: `user-${i}`,
      username: `user${i}`,
      domain: i % 4 === 0 ? undefined : domains[i % domains.length], // Some users have no domain
      display_name: `User ${i}`,
      is_enabled: Math.random() > 0.1,
      require_2fa: Math.random() > 0.2,
      locked_until: Math.random() > 0.95 ? new Date(Date.now() + 30 * 60 * 1000).toISOString() : undefined,
      created_at: new Date(Date.now() - Math.random() * 90 * 24 * 60 * 60 * 1000).toISOString(),
      updated_at: new Date(Date.now() - Math.random() * 7 * 24 * 60 * 60 * 1000).toISOString(),
    });
  }
  
  return users;
};

// Seeded random function for consistent mock data
const seededRandom = (seed: number) => {
  const x = Math.sin(seed) * 10000;
  return x - Math.floor(x);
};

const generateMockMachines = (count: number = 25): Machine[] => {
  const osVersions = ['Windows 10', 'Windows 11', 'Windows Server 2019', 'Windows Server 2022'];
  const registrationMethods = ['automatic', 'deploy_token', 'manual_token'];
  const machines: Machine[] = [];
  
  for (let i = 1; i <= count; i++) {
    // Generate deterministic GUID based on machine index
    const seed = i * 1000;
    const guidParts = [
      Math.floor(seededRandom(seed + 1) * 0xffffffff).toString(16).padStart(8, '0'),
      Math.floor(seededRandom(seed + 2) * 0xffff).toString(16).padStart(4, '0'),
      '4' + Math.floor(seededRandom(seed + 3) * 0xfff).toString(16).padStart(3, '0'),
      'a' + Math.floor(seededRandom(seed + 4) * 0xfff).toString(16).padStart(3, '0'),
      Math.floor(seededRandom(seed + 5) * 0xffffffffffff).toString(16).padStart(12, '0')
    ];
    const machineGuid = guidParts.join('-');
    
    machines.push({
      id: machineGuid, // Use GUID as the ID to match navigation
      machine_guid: machineGuid,
      hostname: `WORKSTATION-${i.toString().padStart(3, '0')}`,
      ip_address: `192.168.1.${100 + i}`,
      os_version: osVersions[i % osVersions.length],
      credential_provider_version: `3.0.${Math.floor(seededRandom(seed + 6) * 10)}`,
      is_enabled: seededRandom(seed + 7) > 0.05,
      registration_method: registrationMethods[i % registrationMethods.length],
      last_seen: seededRandom(seed + 8) > 0.3 ? new Date(Date.now() - seededRandom(seed + 9) * 24 * 60 * 60 * 1000).toISOString() : undefined,
      created_at: new Date(Date.now() - seededRandom(seed + 10) * 60 * 24 * 60 * 60 * 1000).toISOString(),
      updated_at: new Date(Date.now() - seededRandom(seed + 11) * 7 * 24 * 60 * 60 * 1000).toISOString(),
    });
  }
  
  return machines;
};

const generateMockDashboardStats = (): DashboardStats => ({
  total_users: 127,
  active_users: 89,
  total_machines: 45,
  active_machines: 38,
  totp_setups_today: 12,
  auth_attempts_today: 456,
  failed_attempts_today: 23,
  locked_accounts: 3,
});

// API functions
export const apiService = {
  // Health check
  async healthCheck(): Promise<any> {
    const response = await api.get('/health');
    return response.data;
  },

  // Dashboard
  async getDashboardStats(): Promise<DashboardStats> {
    try {
      const response = await api.get('/users/stats');
      return response.data;
    } catch (error) {
      // Fallback to mock data if API fails
      console.warn('Failed to fetch dashboard stats, using mock data:', error);
      return generateMockDashboardStats();
    }
  },

  async getRecentActivity(limit: number = 10): Promise<any[]> {
    try {
      const response = await api.get(`/users/activity?limit=${limit}`);
      return response.data;
    } catch (error) {
      // Fallback to mock data if API fails
      console.warn('Failed to fetch recent activity, using mock data:', error);
      return [];
    }
  },

  // Users
  async getUsers(page: number = 1, limit: number = 20): Promise<{ users: User[], total: number }> {
    try {
      const response = await api.get('/users', {
        params: { page, limit }
      });
      return response.data;
    } catch (error) {
      // Fallback to mock data if API fails
      console.warn('Failed to fetch users, using mock data:', error);
      const allUsers = generateMockUsers(127);
      const startIndex = (page - 1) * limit;
      const users = allUsers.slice(startIndex, startIndex + limit);
      return { users, total: allUsers.length };
    }
  },

  async getUserById(id: string): Promise<User> {
    try {
      const response = await api.get(`/users/${id}`);
      return response.data;
    } catch (error) {
      // Fallback to mock data if API fails
      console.warn('Failed to fetch user, using mock data:', error);
      const users = generateMockUsers();
      const user = users.find(u => u.id === id);
      if (!user) throw new Error('User not found');
      return user;
    }
  },

  async updateUser(id: string, updates: Partial<User>): Promise<User> {
    try {
      const response = await api.put(`/users/${id}`, updates);
      return response.data;
    } catch (error) {
      // Fallback to mock behavior if API fails
      console.warn('Failed to update user, using mock behavior:', error);
      const user = await this.getUserById(id);
      return { ...user, ...updates, updated_at: new Date().toISOString() };
    }
  },

  async deleteUser(id: string): Promise<void> {
    try {
      await api.delete(`/users/${id}`);
    } catch (error) {
      console.warn('Failed to delete user:', error);
      // For delete operations, we'll let the error propagate
      throw error;
    }
  },

  // Machines
  async getMachines(page: number = 1, limit: number = 20): Promise<{ machines: Machine[], total: number }> {
    try {
      const response = await api.get('/admin/machines');
      // The debug endpoint returns all machines, so we'll paginate client-side for now
      const allMachines = response.data.machines || [];
      const startIndex = (page - 1) * limit;
      const machines = allMachines.slice(startIndex, startIndex + limit);
      
      return {
        machines,
        total: allMachines.length
      };
    } catch (error) {
      // Fallback to mock data if API fails
      console.warn('Failed to fetch machines, using mock data:', error);
      const allMachines = generateMockMachines(45);
      const startIndex = (page - 1) * limit;
      const machines = allMachines.slice(startIndex, startIndex + limit);
      return { machines, total: allMachines.length };
    }
  },

  async getMachineById(id: string): Promise<Machine> {
    try {
      const response = await api.get(`/admin/machines/${id}`);
      return response.data;
    } catch (error) {
      console.warn('Failed to fetch machine from backend, using mock data:', error);
      // Fallback to mock implementation - generate enough machines to cover the ID range
      const machines = generateMockMachines(100);
      const machine = machines.find(m => m.id === id);
      if (!machine) throw new Error('Machine not found');
      return machine;
    }
  },

  async updateMachine(id: string, updates: Partial<Machine>): Promise<Machine> {
    // Mock implementation
    const machine = await this.getMachineById(id);
    return { ...machine, ...updates, updated_at: new Date().toISOString() };
  },

  async deleteMachine(_id: string): Promise<void> {
    // Mock implementation
    return new Promise((resolve) => {
      setTimeout(() => resolve(), 300);
    });
  },

  // Authentication
  async checkUserStatus(username: string, domain: string, _machineGuid: string): Promise<UserStatusResponse> {
    const response = await api.post('/auth/user/status', {
      username,
      domain
    });
    return response.data;
  },

  async setupTOTP(username: string, domain: string, deviceName: string): Promise<TOTPSetupResponse> {
    const response = await api.post('/auth/user/setup-totp', {
      username,
      domain,
      device_name: deviceName
    });
    return response.data;
  },

  async setupYubiKeyOATH(username: string, domain: string, deviceName: string, slot: number = 1): Promise<TOTPSetupResponse> {
    const response = await api.post('/auth/user/setup-yubikey-oath', {
      username,
      domain,
      device_name: deviceName,
      slot
    });
    return response.data;
  },

  // 2FA Management
  async getUser2FAMethods(userId: string): Promise<any> {
    const response = await api.get(`/users/${userId}/2fa-methods`);
    return response.data;
  },

  async deleteUser2FAMethod(userId: string, methodId: string): Promise<any> {
    const response = await api.delete(`/users/${userId}/2fa-methods/${methodId}`);
    return response.data;
  },

  async disableUser2FAMethod(userId: string, methodId: string): Promise<any> {
    const response = await api.post(`/users/${userId}/2fa-methods/${methodId}/disable`);
    return response.data;
  },

  async enableUser2FAMethod(userId: string, methodId: string): Promise<any> {
    const response = await api.post(`/users/${userId}/2fa-methods/${methodId}/enable`);
    return response.data;
  },

  async validateOTP(request: OTPValidationRequest): Promise<OTPValidationResponse> {
    const response = await api.post('/auth/validate-otp', request);
    return response.data;
  },

  // Local secret storage management
  async enableOfflineCache(userId: string, methodId: string): Promise<any> {
    const response = await api.post(`/users/${userId}/2fa-methods/${methodId}/enable-offline-cache`);
    return response.data;
  },

  async disableOfflineCache(userId: string, methodId: string): Promise<any> {
    const response = await api.post(`/users/${userId}/2fa-methods/${methodId}/disable-offline-cache`);
    return response.data;
  },

  async enableLocalSecretStorage(userId: string, methodId: string): Promise<any> {
    const response = await api.post(`/users/${userId}/2fa-methods/${methodId}/enable-local-secret`);
    return response.data;
  },

  async disableLocalSecretStorage(userId: string, methodId: string): Promise<any> {
    const response = await api.post(`/users/${userId}/2fa-methods/${methodId}/disable-local-secret`);
    return response.data;
  },

  async enableUserLocalSecretStorage(userId: string): Promise<any> {
    const response = await api.post(`/users/${userId}/enable-local-secret`);
    return response.data;
  },

  async disableUserLocalSecretStorage(userId: string): Promise<any> {
    const response = await api.post(`/users/${userId}/disable-local-secret`);
    return response.data;
  },

  // Machine registration
  async registerMachineAutomatic(request: MachineRegistrationRequest): Promise<MachineRegistrationResponse> {
    const response = await api.post('/machines/register/auto', request);
    return response.data;
  },

  async registerMachineWithDeployToken(request: any): Promise<MachineRegistrationResponse> {
    const response = await api.post('/machines/register/deploy-token', request);
    return response.data;
  },

  async registerMachineWithManualToken(request: any): Promise<MachineRegistrationResponse> {
    const response = await api.post('/machines/register/manual-token', request);
    return response.data;
  },

  // Admin Authentication
  async adminLogin(username: string, password: string): Promise<any> {
    const response = await api.post('/admin/login', {
      username,
      password
    });
    
    // Store the admin token if login is successful
    if (response.data.success && response.data.token) {
      localStorage.setItem('admin-token', response.data.token);
    }
    
    return response.data;
  },

  async adminLogout(): Promise<void> {
    try {
      await api.post('/admin/logout');
    } finally {
      // Always clear the token, even if the API call fails
      localStorage.removeItem('admin-token');
    }
  },

  async getAdminProfile(): Promise<any> {
    const response = await api.get('/admin/profile');
    return response.data;
  },

  async changeAdminPassword(currentPassword: string, newPassword: string): Promise<any> {
    const response = await api.post('/admin/change-password', {
      current_password: currentPassword,
      new_password: newPassword
    });
    return response.data;
  },

  // User Management Actions
  async createUser(userData: any): Promise<User> {
    const response = await api.post('/users', userData);
    return response.data;
  },

  async lockUser(id: string, durationMinutes: number = 30): Promise<any> {
    const response = await api.post(`/users/${id}/lock`, {
      duration_minutes: durationMinutes
    });
    return response.data;
  },

  async unlockUser(id: string): Promise<any> {
    const response = await api.post(`/users/${id}/unlock`);
    return response.data;
  },

  async enableUser(id: string): Promise<any> {
    const response = await api.post(`/users/${id}/enable`);
    return response.data;
  },

  async disableUser(id: string): Promise<any> {
    const response = await api.post(`/users/${id}/disable`);
    return response.data;
  },

  // Global Settings
  async getGlobalSettings(): Promise<any> {
    try {
      const response = await api.get('/admin/settings/global');
      return response.data;
    } catch (error) {
      console.warn('Failed to fetch global settings, using mock data:', error);
      // Return mock global settings
      return {
        server: {
          endpoint: "https://localhost:8443/api/v1",
          timeout_seconds: 30,
          retry_attempts: 3,
          tls_verify: true,
          port: 8443,
          protocol: "https"
        },
        twofa: {
          enabled: true,
          enforcement_mode: "all_users",
          require_for_rdp: true
        },
        offline: {
          enabled: true,
          cache_duration_hours: 72,
          max_cached_codes: 50
        },
        logging: {
          level: "info",
          local_file: "C:\\ProgramData\\DoubleCheck\\logs\\credprov.log",
          send_to_server: true,
          buffer_size: 100
        }
      };
    }
  },

  async updateGlobalSettings(settings: any): Promise<any> {
    try {
      const response = await api.put('/admin/settings/global', settings);
      return response.data;
    } catch (error) {
      console.warn('Failed to update global settings, using mock behavior:', error);
      // Mock successful update
      return settings;
    }
  },

  // Machine-specific Settings
  async getMachineConfig(machineId: string): Promise<any> {
    try {
      const response = await api.get(`/admin/machines/${machineId}/config`);
      return response.data;
    } catch (error) {
      console.warn('Failed to fetch machine config, using mock data:', error);
      // Return mock machine-specific config (same structure as global)
      return {
        server: {
          endpoint: "https://localhost:8443/api/v1",
          timeout_seconds: 30,
          retry_attempts: 3,
          tls_verify: true,
          port: 8443,
          protocol: "https"
        },
        twofa: {
          enabled: true,
          enforcement_mode: "all_users",
          require_for_rdp: true
        },
        offline: {
          enabled: true,
          cache_duration_hours: 72,
          max_cached_codes: 50
        },
        logging: {
          level: "info",
          local_file: "C:\\ProgramData\\DoubleCheck\\logs\\credprov.log",
          send_to_server: true,
          buffer_size: 100
        }
      };
    }
  },

  async updateMachineConfig(machineId: string, config: any): Promise<any> {
    try {
      const response = await api.put(`/admin/machines/${machineId}/config`, config);
      return response.data;
    } catch (error) {
      console.warn('Failed to update machine config, using mock behavior:', error);
      // Mock successful update
      return config;
    }
  },

  // Machine Configuration Control
  async enableMachineConfig(machineId: string): Promise<any> {
    try {
      const response = await api.post(`/admin/machines/${machineId}/config/enable`);
      return response.data;
    } catch (error) {
      console.error('Failed to enable machine config:', error);
      throw error;
    }
  },

  async disableMachineConfig(machineId: string): Promise<any> {
    try {
      const response = await api.post(`/admin/machines/${machineId}/config/disable`);
      return response.data;
    } catch (error) {
      console.error('Failed to disable machine config:', error);
      throw error;
    }
  },

  async getMachineConfigStatus(machineId: string): Promise<{hasCustomConfig: boolean, customConfigEnabled: boolean}> {
    try {
      // Check if machine has custom config by trying to fetch it
      // We can differentiate between global and custom config by checking the response
      await api.get(`/admin/machines/${machineId}/config`);
      
      // For now, we'll assume if we get a response, we need to check if it's custom or global
      // This is a placeholder - ideally we'd have a dedicated endpoint for this
      return {
        hasCustomConfig: true, // We'll implement proper detection later
        customConfigEnabled: true // We'll implement proper detection later  
      };
    } catch (error) {
      console.warn('Failed to get machine config status:', error);
      return {
        hasCustomConfig: false,
        customConfigEnabled: false
      };
    }
  },

  // Machine Logs
  async getMachineLogs(machineId: string, limit: number = 100): Promise<any[]> {
    try {
      const response = await api.get(`/admin/machines/${machineId}/logs`, {
        params: { limit }
      });
      return response.data;
    } catch (error) {
      console.warn('Failed to fetch machine logs, using mock data:', error);
      // Return mock log data
      const mockLogs = [];
      const levels = ['info', 'warn', 'error', 'debug'];
      const components = ['ConfigService', 'AuthenticationService', 'RegistrationService', 'NetworkService'];
      const messages = [
        'Machine heartbeat sent successfully',
        'Configuration updated from server',
        'User authentication attempt',
        'Failed to connect to server',
        'OTP validation successful',
        'Machine registration completed',
        'Client secret updated',
        'Cache cleared due to timeout',
        'Log file rotated',
        'Service started successfully'
      ];

      for (let i = 0; i < limit; i++) {
        mockLogs.push({
          id: `log-${i}`,
          timestamp: new Date(Date.now() - i * 60000).toISOString(),
          level: levels[Math.floor(Math.random() * levels.length)],
          component: components[Math.floor(Math.random() * components.length)],
          message: messages[Math.floor(Math.random() * messages.length)]
        });
      }

      return mockLogs;
    }
  },

  // Token Management
  async getDeployTokens(): Promise<any[]> {
    try {
      const response = await api.get('/admin/tokens/deploy');
      return response.data;
    } catch (error) {
      console.warn('Failed to fetch deploy tokens, using mock data:', error);
      return [
        {
          id: '1',
          name: 'HR Deployment',
          used_count: 12,
          max_uses: 50,
          expires_at: new Date(Date.now() + 30 * 24 * 60 * 60 * 1000).toISOString(),
          is_enabled: true,
          created_by: 'admin',
          created_at: new Date(Date.now() - 7 * 24 * 60 * 60 * 1000).toISOString()
        },
        {
          id: '2',
          name: 'IT Department',
          used_count: 45,
          max_uses: null,
          expires_at: null,
          is_enabled: true,
          created_by: 'admin',
          created_at: new Date(Date.now() - 14 * 24 * 60 * 60 * 1000).toISOString()
        }
      ];
    }
  },

  async createDeployToken(tokenData: any): Promise<any> {
    try {
      const response = await api.post('/admin/tokens/deploy', tokenData);
      return response.data;
    } catch (error) {
      console.warn('Failed to create deploy token, using mock behavior:', error);
      return {
        id: Math.random().toString(36),
        token: `dt_${Math.random().toString(36).substring(2, 15)}`,
        ...tokenData,
        created_at: new Date().toISOString()
      };
    }
  },

  async updateDeployToken(id: string, updates: any): Promise<any> {
    try {
      const response = await api.put(`/admin/tokens/deploy/${id}`, updates);
      return response.data;
    } catch (error) {
      console.warn('Failed to update deploy token, using mock behavior:', error);
      return { id, ...updates };
    }
  },

  async deleteDeployToken(id: string): Promise<void> {
    try {
      await api.delete(`/admin/tokens/deploy/${id}`);
    } catch (error) {
      console.warn('Failed to delete deploy token:', error);
    }
  },

  async getManualTokens(): Promise<any[]> {
    try {
      const response = await api.get('/admin/tokens/manual');
      return response.data;
    } catch (error) {
      console.warn('Failed to fetch manual tokens, using mock data:', error);
      return [
        {
          id: '1',
          machine_guid: 'a1b2c3d4-e5f6-7890-abcd-ef1234567890',
          expires_at: new Date(Date.now() + 24 * 60 * 60 * 1000).toISOString(),
          is_used: false,
          used_at: null,
          created_by: 'admin',
          created_at: new Date(Date.now() - 2 * 60 * 60 * 1000).toISOString()
        }
      ];
    }
  },

  async createManualToken(tokenData: any): Promise<any> {
    try {
      const response = await api.post('/admin/tokens/manual', tokenData);
      return response.data;
    } catch (error) {
      console.warn('Failed to create manual token, using mock behavior:', error);
      return {
        id: Math.random().toString(36),
        token: `mt_${Math.random().toString(36).substring(2, 15)}`,
        ...tokenData,
        created_at: new Date().toISOString()
      };
    }
  },

  async deleteManualToken(id: string): Promise<void> {
    try {
      await api.delete(`/admin/tokens/manual/${id}`);
    } catch (error) {
      console.warn('Failed to delete manual token:', error);
    }
  },

  // Setup endpoints (no auth required)
  async checkSetupStatus(): Promise<{requires_setup: boolean}> {
    try {
      const response = await api.get('/setup/status');
      return response.data;
    } catch (error) {
      console.error('Failed to check setup status:', error);
      throw error;
    }
  },

  async initializeSetup(setupData: {username: string, email: string, password: string}): Promise<any> {
    try {
      const response = await api.post('/setup/initialize', setupData);
      return response.data;
    } catch (error) {
      console.error('Failed to initialize setup:', error);
      throw error;
    }
  },

  // AD Sync API functions
  async getADSyncConfig(): Promise<{success: boolean, data: ADSyncConfig}> {
    try {
      const response = await api.get('/ad-sync/config');
      return response.data;
    } catch (error) {
      console.warn('Failed to fetch AD sync config, using default:', error);
      return {
        success: true,
        data: {
          enabled: false,
          sync_mode: 'ldap',
          schedule: '0 */6 * * *',
          default_org: 'default.local',
          attribute_map: {
            username: 'sAMAccountName',
            display_name: 'displayName',
            email: 'mail',
            user_sid: 'objectSid',
            department: 'department',
            title: 'title'
          }
        }
      };
    }
  },

  async updateADSyncConfig(config: ADSyncConfig): Promise<{success: boolean, data: ADSyncConfig}> {
    try {
      const response = await api.put('/ad-sync/config', config);
      return response.data;
    } catch (error) {
      console.error('Failed to update AD sync config:', error);
      throw error;
    }
  },

  async testADConnection(config: ADSyncConfig): Promise<ConnectionTestResult> {
    try {
      const response = await api.post('/ad-sync/test-connection', config);
      return response.data;
    } catch (error) {
      console.error('Failed to test AD connection:', error);
      // Return mock failure for demo
      return {
        success: false,
        connected: false,
        error: 'Connection test failed',
        message: error instanceof Error ? error.message : 'Unknown error occurred',
        tested_at: new Date().toISOString()
      };
    }
  },

  async startADSync(): Promise<SyncResult> {
    try {
      const response = await api.post('/ad-sync/start');
      return response.data;
    } catch (error) {
      console.error('Failed to start AD sync:', error);
      throw error;
    }
  },

  async getSyncHistory(limit: number = 20): Promise<{success: boolean, data: ADSyncJob[]}> {
    try {
      const response = await api.get('/ad-sync/history', {
        params: { limit }
      });
      return response.data;
    } catch (error) {
      console.warn('Failed to fetch sync history, using mock data:', error);
      // Generate mock sync jobs
      const mockJobs: ADSyncJob[] = [];
      const statuses: ('completed' | 'failed' | 'running')[] = ['completed', 'failed', 'running'];
      const modes: ('ldap' | 'entra')[] = ['ldap', 'entra'];
      
      for (let i = 0; i < limit; i++) {
        const status = statuses[Math.floor(Math.random() * statuses.length)];
        const isRunning = status === 'running';
        const startTime = new Date(Date.now() - Math.random() * 30 * 24 * 60 * 60 * 1000);
        const duration = isRunning ? undefined : Math.floor(Math.random() * 300) + 30;
        
        mockJobs.push({
          job_id: `job_${Date.now()}_${i}`,
          sync_mode: modes[Math.floor(Math.random() * modes.length)],
          status,
          started_at: startTime.toISOString(),
          completed_at: isRunning ? undefined : new Date(startTime.getTime() + (duration || 0) * 1000).toISOString(),
          duration_seconds: duration,
          users_found: Math.floor(Math.random() * 100) + 20,
          users_created: Math.floor(Math.random() * 10),
          users_updated: Math.floor(Math.random() * 25),
          errors_count: status === 'failed' ? Math.floor(Math.random() * 5) + 1 : 0,
          error_details: status === 'failed' ? [
            'Connection timeout to LDAP server',
            'Invalid bind credentials',
            'Some user objects could not be processed'
          ] : undefined
        });
      }
      
      return {
        success: true,
        data: mockJobs.sort((a, b) => new Date(b.started_at).getTime() - new Date(a.started_at).getTime())
      };
    }
  },

  async getSyncJobDetails(jobId: string): Promise<{success: boolean, data: ADSyncJob}> {
    try {
      const response = await api.get(`/ad-sync/jobs/${jobId}`);
      return response.data;
    } catch (error) {
      console.error('Failed to fetch sync job details:', error);
      throw error;
    }
  },

  async getADSyncStats(): Promise<{success: boolean, data: ADSyncStats}> {
    try {
      const response = await api.get('/ad-sync/stats');
      return response.data;
    } catch (error) {
      console.warn('Failed to fetch AD sync stats, using mock data:', error);
      return {
        success: true,
        data: {
          period_days: 30,
          total_jobs: 45,
          successful_jobs: 40,
          failed_jobs: 5,
          total_users_found: 2340,
          total_created: 123,
          total_updated: 456,
          last_sync_at: new Date(Date.now() - 2 * 60 * 60 * 1000).toISOString(),
          last_sync_status: 'completed'
        }
      };
    }
  },

  async listEntraGroups(config: ADSyncConfig): Promise<EntraGroupsResponse> {
    try {
      const response = await api.post('/ad-sync/groups', config);
      return response.data;
    } catch (error) {
      console.error('Failed to list Entra groups:', error);
      throw error;
    }
  }
};

// Export individual functions for convenience
export const {
  getADSyncConfig,
  updateADSyncConfig,
  testADConnection,
  startADSync,
  getSyncHistory,
  getSyncJobDetails,
  getADSyncStats,
  listEntraGroups
} = apiService;

export default apiService;