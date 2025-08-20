import { create } from 'zustand';
import { persist, createJSONStorage } from 'zustand/middleware';

interface AuthState {
  isAuthenticated: boolean;
  user: {
    username: string;
    role: string;
  } | null;
  token: string | null;
  machineGuid: string | null;
  login: (username: string, password: string, machineGuid: string) => Promise<boolean>;
  logout: () => void;
}

export const useAuthStore = create<AuthState>()(
  persist(
    (set) => ({
      isAuthenticated: false,
      user: null,
      token: null,
      machineGuid: null,
      
      login: async (username: string, password: string, machineGuid: string) => {
        // For now, this is a mock implementation
        // In a real application, you would call your authentication API
        if (username === 'admin' && password === 'admin123') {
          set({
            isAuthenticated: true,
            user: {
              username,
              role: 'admin'
            },
            token: 'mock-token',
            machineGuid
          });
          return true;
        }
        return false;
      },
      
      logout: () => {
        set({
          isAuthenticated: false,
          user: null,
          token: null,
          machineGuid: null
        });
      }
    }),
    {
      name: 'auth-storage',
      storage: createJSONStorage(() => localStorage),
      partialize: (state) => ({
        isAuthenticated: state.isAuthenticated,
        user: state.user,
        token: state.token,
        machineGuid: state.machineGuid
      })
    }
  )
);