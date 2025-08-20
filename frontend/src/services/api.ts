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
  DashboardStats
} from '../types/api';

const API_BASE_URL = import.meta.env.VITE_API_BASE_URL || 'http://localhost:8080/api/v1';

const api = axios.create({
  baseURL: API_BASE_URL,
  headers: {
    'Content-Type': 'application/json',
  },
});

// Add request interceptor to include auth headers
api.interceptors.request.use((config) => {
  // In a real application, you would get these from your auth store
  const token = localStorage.getItem('auth-token');
  const machineGuid = localStorage.getItem('machine-guid');
  
  if (token) {
    config.headers.Authorization = `Bearer ${token}`;
  }
  if (machineGuid) {
    config.headers['X-Machine-GUID'] = machineGuid;
  }
  
  return config;
});

// Add response interceptor to handle errors
api.interceptors.response.use(
  (response) => response,
  (error) => {
    if (error.response?.status === 401) {
      // Handle unauthorized access
      localStorage.removeItem('auth-token');
      localStorage.removeItem('machine-guid');
      window.location.href = '/login';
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
      domain: domains[i % domains.length],
      display_name: `User ${i}`,
      is_enabled: Math.random() > 0.1,
      require_2fa: Math.random() > 0.2,
      max_failed_attempts: 3,
      lockout_duration_minutes: 30,
      locked_until: Math.random() > 0.95 ? new Date(Date.now() + 30 * 60 * 1000).toISOString() : undefined,
      created_at: new Date(Date.now() - Math.random() * 90 * 24 * 60 * 60 * 1000).toISOString(),
      updated_at: new Date(Date.now() - Math.random() * 7 * 24 * 60 * 60 * 1000).toISOString(),
    });
  }
  
  return users;
};

const generateMockMachines = (count: number = 25): Machine[] => {
  const osVersions = ['Windows 10', 'Windows 11', 'Windows Server 2019', 'Windows Server 2022'];
  const registrationMethods = ['automatic', 'deploy_token', 'manual_token'];
  const machines: Machine[] = [];
  
  for (let i = 1; i <= count; i++) {
    machines.push({
      id: `machine-${i}`,
      machine_guid: `{${(Math.random().toString(36) + '00000000000000000').slice(2, 10)}-${(Math.random().toString(36) + '00000000000000000').slice(2, 6)}-4${(Math.random().toString(36) + '00000000000000000').slice(2, 5)}-a${(Math.random().toString(36) + '00000000000000000').slice(2, 5)}-${(Math.random().toString(36) + '00000000000000000').slice(2, 14)}}`,
      hostname: `WORKSTATION-${i.toString().padStart(3, '0')}`,
      ip_address: `192.168.1.${100 + i}`,
      os_version: osVersions[i % osVersions.length],
      credential_provider_version: `3.0.${Math.floor(Math.random() * 10)}`,
      is_enabled: Math.random() > 0.05,
      registration_method: registrationMethods[i % registrationMethods.length],
      last_seen: Math.random() > 0.3 ? new Date(Date.now() - Math.random() * 24 * 60 * 60 * 1000).toISOString() : undefined,
      created_at: new Date(Date.now() - Math.random() * 60 * 24 * 60 * 60 * 1000).toISOString(),
      updated_at: new Date(Date.now() - Math.random() * 7 * 24 * 60 * 60 * 1000).toISOString(),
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
    // Mock implementation - replace with real API call
    return new Promise((resolve) => {
      setTimeout(() => resolve(generateMockDashboardStats()), 300);
    });
  },

  // Users
  async getUsers(page: number = 1, limit: number = 20): Promise<{ users: User[], total: number }> {
    // Mock implementation - replace with real API call
    return new Promise((resolve) => {
      const allUsers = generateMockUsers(127);
      const startIndex = (page - 1) * limit;
      const users = allUsers.slice(startIndex, startIndex + limit);
      
      setTimeout(() => resolve({
        users,
        total: allUsers.length
      }), 500);
    });
  },

  async getUserById(_id: string): Promise<User> {
    // Mock implementation
    const users = generateMockUsers();
    const user = users.find(u => u.id === id);
    if (!user) throw new Error('User not found');
    return user;
  },

  async updateUser(id: string, updates: Partial<User>): Promise<User> {
    // Mock implementation
    const user = await this.getUserById(id);
    return { ...user, ...updates, updated_at: new Date().toISOString() };
  },

  async deleteUser(id: string): Promise<void> {
    // Mock implementation
    return new Promise((resolve) => {
      setTimeout(() => resolve(), 300);
    });
  },

  // Machines
  async getMachines(page: number = 1, limit: number = 20): Promise<{ machines: Machine[], total: number }> {
    // Mock implementation - replace with real API call
    return new Promise((resolve) => {
      const allMachines = generateMockMachines(45);
      const startIndex = (page - 1) * limit;
      const machines = allMachines.slice(startIndex, startIndex + limit);
      
      setTimeout(() => resolve({
        machines,
        total: allMachines.length
      }), 500);
    });
  },

  async getMachineById(_id: string): Promise<Machine> {
    // Mock implementation
    const machines = generateMockMachines();
    const machine = machines.find(m => m.id === id);
    if (!machine) throw new Error('Machine not found');
    return machine;
  },

  async updateMachine(id: string, updates: Partial<Machine>): Promise<Machine> {
    // Mock implementation
    const machine = await this.getMachineById(id);
    return { ...machine, ...updates, updated_at: new Date().toISOString() };
  },

  async deleteMachine(id: string): Promise<void> {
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

  async validateOTP(request: OTPValidationRequest): Promise<OTPValidationResponse> {
    const response = await api.post('/auth/validate-otp', request);
    return response.data;
  },

  // Machine registration
  async registerMachineAutomatic(request: MachineRegistrationRequest): Promise<MachineRegistrationResponse> {
    const response = await api.post('/machines/register/auto', request);
    return response.data;
  },
};

export default apiService;