"use client";

import { create } from "zustand";

interface Staff {
  id: string;
  name: string;
  email: string;
  role: "admin" | "staff";
}

interface Tool {
  _id: string;
  tool_name: string;
  qr_code: string;
  status: "available" | "taken" | "maintenance";
  current_holder?: string;
}

interface AuthStore {
  token: string | null;
  staff: Staff | null;
  isAuthenticated: boolean;
  setAuth: (token: string, staff: Staff) => void;
  logout: () => void;
}

interface ToolStore {
  tools: Tool[];
  selectedTools: string[];
  setTools: (tools: Tool[]) => void;
  toggleTool: (toolId: string) => void;
  clearSelection: () => void;
}

interface AppStore {
  currentStaff: Staff | null;
  isRFIDAuthenticated: boolean;
  webSocketConnected: boolean;
  setCurrentStaff: (staff: Staff | null) => void;
  setRFIDAuthenticated: (value: boolean) => void;
  setWebSocketConnected: (value: boolean) => void;
}

export const useAuth = create<AuthStore>((set) => ({
  token: null,
  staff: null,
  isAuthenticated: false,
  setAuth: (token, staff) => {
    if (typeof window !== "undefined") {
      localStorage.setItem("token", token);
      localStorage.setItem("staff", JSON.stringify(staff));
    }
    set({ token, staff, isAuthenticated: true });
  },
  logout: () => {
    if (typeof window !== "undefined") {
      localStorage.removeItem("token");
      localStorage.removeItem("staff");
    }
    set({ token: null, staff: null, isAuthenticated: false });
  },
}));

export const useTools = create<ToolStore>((set) => ({
  tools: [],
  selectedTools: [],
  setTools: (tools) => set({ tools }),
  toggleTool: (toolId) =>
    set((state) => {
      const isSelected = state.selectedTools.includes(toolId);
      return {
        selectedTools: isSelected
          ? state.selectedTools.filter((id) => id !== toolId)
          : [...state.selectedTools, toolId],
      };
    }),
  clearSelection: () => set({ selectedTools: [] }),
}));

export const useApp = create<AppStore>((set) => ({
  currentStaff: null,
  isRFIDAuthenticated: false,
  webSocketConnected: false,
  setCurrentStaff: (staff) => set({ currentStaff: staff }),
  setRFIDAuthenticated: (value) => set({ isRFIDAuthenticated: value }),
  setWebSocketConnected: (value) => set({ webSocketConnected: value }),
}));
