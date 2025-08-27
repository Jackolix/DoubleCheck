import { create } from 'zustand';
import { persist, createJSONStorage } from 'zustand/middleware';
import { apiService } from '../services/api';

interface AuthState {
  isAuthenticated: boolean;
  user: {
    id?: string;
    username: string;
    email?: string;
    role: string;
  } | null;
  token: string | null;
  login: (username: string, password: string) => Promise<boolean>;
  logout: () => Promise<void>;
}

export const useAuthStore = create<AuthState>()(
  persist(
    (set) => ({
      isAuthenticated: false,
      user: null,
      token: null,
      
      login: async (username: string, password: string) => {
        try {
          const response = await apiService.adminLogin(username, password);
          
          if (response?.success && response?.token) {
            // Store token in localStorage for API interceptor
            localStorage.setItem('admin-token', response.token);
            
            // Set authentication state
            set({
              isAuthenticated: true,
              user: {
                id: '',
                username: username,
                email: '',
                role: 'admin'
              },
              token: response.token
            });
            
            return true;
          }
          return false;
        } catch (error) {
          console.error('Login failed:', error);
          // Clear any stored tokens on login failure
          localStorage.removeItem('admin-token');
          set({
            isAuthenticated: false,
            user: null,
            token: null
          });
          return false;
        }
      },
      
      logout: async () => {
        try {
          await apiService.adminLogout();
        } catch (error) {
          console.error('Logout error:', error);
        } finally {
          // Remove admin token from localStorage
          localStorage.removeItem('admin-token');
          
          set({
            isAuthenticated: false,
            user: null,
            token: null
          });
        }
      }
    }),
    {
      name: 'auth-storage',
      storage: createJSONStorage(() => localStorage),
      partialize: (state) => ({
        isAuthenticated: state.isAuthenticated,
        user: state.user,
        token: state.token
      }),
      onRehydrateStorage: () => (state, error) => {
        if (error) {
          console.error('Failed to rehydrate auth store:', error);
          // Clear any corrupted data
          localStorage.removeItem('admin-token');
          localStorage.removeItem('auth-storage');
          return;
        }
        
        // When the store rehydrates, sync the token to localStorage for API interceptor
        if (state?.token && state?.isAuthenticated) {
          localStorage.setItem('admin-token', state.token);
        } else {
          // Ensure no stale tokens remain if user is not authenticated
          localStorage.removeItem('admin-token');
        }
      }
    }
  )
);