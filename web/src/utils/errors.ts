import type { Messages } from '../generated/i18n';
import { ApiError } from '../api';

export function apiErrorText(t: Messages, err: unknown, fallback: string): string {
  if (!(err instanceof ApiError)) return fallback;
  const e = t.errors;
  switch (err.code) {
    case 'bad_request':
      return e.badRequest;
    case 'unauthorized':
      return e.unauthorized;
    case 'csrf_required':
      return e.csrfRequired;
    case 'forbidden_path':
      return e.forbiddenPath;
    case 'not_found':
      return e.notFound;
    case 'method_not_allowed':
      return e.methodNotAllowed;
    case 'cross_mount':
      return e.crossMount;
    case 'rate_limited':
      return e.rateLimited;
    case 'internal':
      return e.internal;
    case 'unsupported':
      return e.unsupported;
    case 'network_error':
      return e.networkError;
    case 'timeout':
      return e.timeout;
    case 'aborted':
      return e.aborted;
    default:
      if (err.code.startsWith('http_')) {
        const status = Number(err.code.slice(5));
        if (status === 0) return e.networkError;
        if (status >= 500) return e.internal;
      }
      return e.unknown(err.code);
  }
}

export function weatherSyncErrorText(t: Messages, code: string): string {
  const w = t.weather;
  switch (code) {
    case 'disabled':
      return w.errDisabled;
    case 'missing_config':
      return w.errMissingConfig;
    case 'https_unsupported':
      return w.errHttpsUnsupported;
    case 'no_wifi':
      return w.errNoWifiCreds;
    case 'wifi_timeout':
      return w.errWifiTimeout;
    case 'http_connect':
      return w.errHttpConnect;
    case 'http_status':
      return w.errHttpStatus;
    case 'http_timeout':
      return w.errHttpTimeout;
    case 'response_too_large':
      return w.errResponseTooLarge;
    case 'parse_failed':
      return w.errParseFailed;
    case 'storage_failed':
      return w.errStorageFailed;
    case 'canceled':
      return w.errCanceled;
    default:
      return code ? `${w.errUnknown} (${code})` : '';
  }
}
