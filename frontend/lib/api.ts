"use client";

import axios from "axios";

const API_URL = process.env.NEXT_PUBLIC_API_URL || "http://localhost:5000";

const api = axios.create({
  baseURL: API_URL,
  timeout: 10000,
});

// Add token to requests
api.interceptors.request.use(
  (config) => {
    const token = localStorage.getItem("token");
    if (token && config.headers) {
      config.headers.Authorization = `Bearer ${token}`;
    }
    return config;
  },
  (error) => Promise.reject(error),
);

export const authAPI = {
  register: (data: any) => api.post("/api/auth/register", data),
  login: (email: string, password: string) =>
    api.post("/api/auth/login", { email, password }),
  authenticateRFID: (rfid_uid: string) =>
    api.post("/api/rfid/authenticate", { rfid_uid }),
};

export const toolsAPI = {
  getAll: () => api.get("/api/tools"),
  create: (data: any) => api.post("/api/tools", data),
  update: (id: string, data: any) => api.patch(`/api/tools/${id}`, data),
  delete: (id: string) => api.delete(`/api/tools/${id}`),
};

export const transactionsAPI = {
  take: (data: any) => api.post("/api/transactions/take", data),
  deposit: (data: any) => api.post("/api/transactions/deposit", data),
  getAll: (params?: any) => api.get("/api/transactions", { params }),
  getTakenItems: (staffId: string) =>
    api.get(`/api/staff/${staffId}/taken-items`),
};

export const analyticsAPI = {
  getDashboard: () => api.get("/api/analytics/dashboard"),
};

export const adminAPI = {
  getStaff: () => api.get("/api/admin/staff"),
  createStaff: (data: any) => api.post("/api/auth/register", data),
  updateStaff: (id: string, data: any) =>
    api.patch(`/api/admin/staff/${id}`, data),
  deleteStaff: (id: string) => api.delete(`/api/admin/staff/${id}`),
};

export default api;
