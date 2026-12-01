import type { ApiEnvelope, AppError, AppErrorCategory } from '../types/api';
import { csrfToken } from '../stores/authStore';
import { updateConfigRevision } from '../stores/deviceStore';

export interface RequestOptions {
  method?: 'GET' | 'POST' | 'PUT' | 'PATCH' | 'DELETE';
  body?: unknown;
  timeoutMs?: number;
  signal?: AbortSignal;
  skipAuthHooks?: boolean;
  headers?: Record<string, string>;
}

export class ApiClientError extends Error {
  readonly appError: AppError;

  constructor(appError: AppError) {
    super(appError.message);
    this.name = 'ApiClientError';
    this.appError = appError;
  }
}

type SessionExpiredHandler = () => void;
type TransportRestrictedHandler = (detail: string | null) => void;

let onSessionExpiredHook: SessionExpiredHandler | null = null;
let onTransportRestrictedHook: TransportRestrictedHandler | null = null;

export function registerApiAuthHooks(hooks: {
  onSessionExpired?: SessionExpiredHandler;
  onTransportRestricted?: TransportRestrictedHandler;
}): void {
  onSessionExpiredHook = hooks.onSessionExpired ?? null;
  onTransportRestrictedHook = hooks.onTransportRestricted ?? null;
}

const DEFAULT_TIMEOUT_MS = 8000;

function parseRetryAfter(raw: string | null | undefined): number | null {
  if (!raw) return null;
  const parsed = Number.parseInt(raw, 10);
  return Number.isFinite(parsed) && parsed > 0 ? parsed : null;
}

function classifyError(
  status: number | null,
  code: string,
  message: string,
  detail: string | null,
  retryAfterSec: number | null,
): AppError {
  let category: AppErrorCategory = 'SERVER_FAILURE';
  let userMessage = message;

  if (code === 'TRANSPORT_SECURITY_REQUIRED' || (status === 503 && code.includes('TRANSPORT'))) {
    category = 'TRANSPORT_RESTRICTED';
    userMessage =
      'Controller requires TLS transport security before authenticating. Provision a local TLS certificate to enable sign-in.';
  } else if (status === 401 || code === 'SESSION_EXPIRED' || code === 'UNAUTHORIZED') {
    category = 'UNAUTHORIZED';
    userMessage =
      code === 'INVALID_CREDENTIALS'
        ? 'Invalid username or password.'
        : 'Your session has expired or is not authenticated. Please sign in again.';
  } else if (status === 403) {
    category = 'FORBIDDEN';
    if (code === 'CSRF_INVALID') {
      userMessage = 'Security token mismatch. Refresh your session and try again.';
    } else if (code === 'PHYSICAL_AUTH_REQUIRED') {
      userMessage = 'Physical authorization on the controller screen is required before continuing.';
    } else {
      userMessage = 'Your role does not have permission to perform this action.';
    }
  } else if (status === 429 || code === 'RATE_LIMITED') {
    category = 'RATE_LIMITED';
    userMessage = retryAfterSec
      ? `Too many requests. Please wait ${retryAfterSec} seconds before retrying.`
      : 'Too many requests. Please wait before trying again.';
  } else if (status === 409) {
    if (code.includes('SAFETY') || code.includes('LOCKOUT') || code.includes('INTERLOCK')) {
      category = 'SAFETY_DENIED';
      userMessage = detail ? `Safety interlock denied command: ${detail}` : `Safety interlock denied command: ${message}`;
    } else {
      category = 'CONFIG_CONFLICT';
      userMessage = 'Configuration or state conflict detected. Refresh and try again.';
    }
  } else if (status === 400 || status === 422) {
    category = 'INVALID_REQUEST';
    userMessage = message || 'The request contained invalid parameters.';
  } else if (status === 404) {
    category = 'RESOURCE_UNAVAILABLE';
    userMessage = 'The requested resource was not found on this controller.';
  } else if (status === 501) {
    category = 'UNSUPPORTED_CAPABILITY';
    userMessage = 'This capability is not supported by the current hardware or sensor configuration.';
  } else if (status === 503) {
    category = 'RESOURCE_UNAVAILABLE';
    userMessage = message || 'Controller service is temporarily unavailable.';
  } else if (status !== null && status >= 500) {
    category = 'SERVER_FAILURE';
    userMessage = 'The controller reported an internal error while handling the request.';
  }

  return {
    category,
    code,
    message,
    userMessage,
    httpStatus: status,
    detail,
    retryAfterSec,
  };
}

function makeNetworkError(category: 'NETWORK_UNAVAILABLE' | 'TIMEOUT' | 'INVALID_RESPONSE', msg: string): ApiClientError {
  const userMessages: Record<typeof category, string> = {
    NETWORK_UNAVAILABLE: 'Unable to reach the TankView controller on the local network.',
    TIMEOUT: 'The TankView controller did not respond in time.',
    INVALID_RESPONSE: 'Received a malformed response from the TankView controller.',
  };
  return new ApiClientError({
    category,
    code: category,
    message: msg,
    userMessage: userMessages[category],
    httpStatus: null,
    detail: null,
    retryAfterSec: null,
  });
}

function processEnvelope<T>(
  status: number,
  rawBody: unknown,
  retryAfterHeader: string | null | undefined,
  skipAuthHooks: boolean,
): T {
  if (!rawBody || typeof rawBody !== 'object') {
    throw makeNetworkError('INVALID_RESPONSE', `Non-JSON response (HTTP ${status})`);
  }

  const envelope = rawBody as Partial<ApiEnvelope<T>>;
  if (envelope.meta && typeof envelope.meta.configRevision === 'number') {
    updateConfigRevision(envelope.meta.configRevision);
  }

  if (envelope.success === true && 'data' in envelope) {
    return envelope.data as T;
  }

  const errCode =
    envelope.success === false && envelope.error?.code ? envelope.error.code : `HTTP_${status}`;
  const errMsg =
    envelope.success === false && envelope.error?.message
      ? envelope.error.message
      : `Request failed with HTTP ${status}`;
  const errDetail = envelope.success === false ? (envelope.error?.detail ?? null) : null;
  const retryAfterSec = parseRetryAfter(retryAfterHeader);

  const appError = classifyError(status, errCode, errMsg, errDetail, retryAfterSec);

  if (!skipAuthHooks) {
    if (appError.category === 'TRANSPORT_RESTRICTED' && onTransportRestrictedHook) {
      onTransportRestrictedHook(appError.detail);
    } else if (
      appError.category === 'UNAUTHORIZED' &&
      errCode !== 'INVALID_CREDENTIALS' &&
      onSessionExpiredHook
    ) {
      onSessionExpiredHook();
    }
  }

  throw new ApiClientError(appError);
}

export async function apiRequest<T>(path: string, options: RequestOptions = {}): Promise<T> {
  const method = options.method ?? 'GET';
  const timeoutMs = options.timeoutMs ?? DEFAULT_TIMEOUT_MS;
  const skipAuthHooks = options.skipAuthHooks ?? false;

  const headers: Record<string, string> = {
    Accept: 'application/json',
    ...options.headers,
  };

  if (options.body !== undefined) {
    headers['Content-Type'] = 'application/json';
  }

  if (method !== 'GET' && csrfToken.value) {
    headers['X-CSRF-Token'] = csrfToken.value;
  }

  // Dev/test mock backend branch — completely tree-shaken out of production builds via __ENABLE_MOCKS__ = false.
  if (__ENABLE_MOCKS__) {
    const { mockBackend } = await import('../mocks/mockBackend');
    try {
      const mockResp = await mockBackend.handleRequest(method, path, options.body, headers);
      return processEnvelope<T>(mockResp.status, mockResp.body, mockResp.headers['retry-after'], skipAuthHooks);
    } catch (err) {
      if (err instanceof ApiClientError) throw err;
      throw makeNetworkError(
        'NETWORK_UNAVAILABLE',
        err instanceof Error ? err.message : 'Mock network failure',
      );
    }
  }

  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), timeoutMs);

  const externalSignal = options.signal;
  const onExternalAbort = () => controller.abort();
  if (externalSignal) {
    if (externalSignal.aborted) {
      clearTimeout(timer);
      controller.abort();
    } else {
      externalSignal.addEventListener('abort', onExternalAbort, { once: true });
    }
  }

  try {
    const response = await fetch(path, {
      method,
      credentials: 'same-origin',
      headers,
      body: options.body !== undefined ? JSON.stringify(options.body) : undefined,
      signal: controller.signal,
    });

    let parsed: unknown;
    try {
      parsed = await response.json();
    } catch {
      throw makeNetworkError('INVALID_RESPONSE', `Invalid JSON payload from ${path} (HTTP ${response.status})`);
    }

    return processEnvelope<T>(
      response.status,
      parsed,
      response.headers.get('retry-after'),
      skipAuthHooks,
    );
  } catch (err) {
    if (err instanceof ApiClientError) {
      throw err;
    }
    if (err instanceof DOMException && err.name === 'AbortError') {
      throw makeNetworkError('TIMEOUT', `Request to ${path} timed out after ${timeoutMs}ms`);
    }
    throw makeNetworkError(
      'NETWORK_UNAVAILABLE',
      err instanceof Error ? err.message : `Network error requesting ${path}`,
    );
  } finally {
    clearTimeout(timer);
    if (externalSignal) {
      externalSignal.removeEventListener('abort', onExternalAbort);
    }
  }
}

export function isApiClientError(err: unknown): err is ApiClientError {
  return err instanceof ApiClientError;
}

export async function apiGetText(path: string, signal?: AbortSignal): Promise<string> {
  if (__ENABLE_MOCKS__) {
    const { mockBackend } = await import('../mocks/mockBackend');
    const mockResp = await mockBackend.handleRequest('GET', path, undefined, { Accept: 'text/csv' });
    if (mockResp.status >= 400) {
      return processEnvelope<string>(mockResp.status, mockResp.body, mockResp.headers['retry-after'], false);
    }
    return typeof mockResp.body === 'string' ? mockResp.body : JSON.stringify(mockResp.body, null, 2);
  }
  const resp = await fetch(path, {
    method: 'GET',
    credentials: 'same-origin',
    headers: { Accept: 'text/csv, application/json' },
    signal,
  });
  if (!resp.ok) {
    let parsed: unknown = null;
    try {
      parsed = await resp.json();
    } catch {
      // fall through
    }
    if (parsed && typeof parsed === 'object') {
      return processEnvelope<string>(resp.status, parsed, resp.headers.get('retry-after'), false);
    }
    throw makeNetworkError('INVALID_RESPONSE', `Export failed with HTTP ${resp.status}`);
  }
  return resp.text();
}
