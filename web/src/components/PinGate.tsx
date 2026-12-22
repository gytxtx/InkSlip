import { useEffect, useState } from 'preact/hooks';
import { ApiError, authenticate, MOCK_ENABLED } from '../api';
import { SUPPORTED_LOCALES, type ExtraMessages, type LocaleCode, type Messages } from '../i18n';
import type { ThemeMode } from '../types';
import { Globe, Lock, Moon, Sun } from './Icons';

interface PinGateProps {
  t: Messages;
  extra: ExtraMessages;
  locale: LocaleCode;
  theme: ThemeMode;
  onToggleLocale: () => void;
  onToggleTheme: () => void;
  onAuthenticated: () => void;
}

export function PinGate({
  t,
  extra,
  locale,
  theme,
  onToggleLocale,
  onToggleTheme,
  onAuthenticated,
}: PinGateProps) {
  const [pin, setPin] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [lockSec, setLockSec] = useState(0);

  const nextLocale = SUPPORTED_LOCALES.find((l) => l.code !== locale) ?? SUPPORTED_LOCALES[0];
  const nextThemeLabel = theme === 'dark' ? extra.themeLight : extra.themeDark;

  useEffect(() => {
    if (!MOCK_ENABLED) return;
    void authenticate('000000').then(onAuthenticated);
  }, [onAuthenticated]);

  useEffect(() => {
    if (lockSec <= 0) return;
    const timer = window.setInterval(() => {
      setLockSec((s) => (s > 1 ? s - 1 : 0));
    }, 1000);
    return () => window.clearInterval(timer);
  }, [lockSec]);

  async function submit(ev: Event) {
    ev.preventDefault();
    const cleaned = pin.replace(/\s+/g, '');
    if (!/^\d{6}$/.test(cleaned)) {
      setError(t.auth.pinInvalid);
      return;
    }
    setBusy(true);
    setError('');
    try {
      await authenticate(cleaned);
      onAuthenticated();
    } catch (err) {
      if (err instanceof ApiError) {
        if (err.retryAfterMs && err.retryAfterMs > 0) {
          const sec = Math.max(1, Math.ceil(err.retryAfterMs / 1000));
          setLockSec(sec);
          setError(t.auth.pinLocked(sec));
        } else if (err.status === 401) {
          setError(t.auth.pinWrong);
        } else {
          setError(t.common.connError);
        }
      } else {
        setError(t.common.connError);
      }
    } finally {
      setBusy(false);
    }
  }

  return (
    <div className="pin-page">
      <form className="card pin-card" onSubmit={submit}>
        <div className="sidebar-brand">
          <div>
            <strong>{t.common.appTitle}</strong>
            <small>{t.auth.pinTitle}</small>
          </div>
          <div className="pin-card-actions">
            <button
              type="button"
              className="icon-button"
              title={nextThemeLabel}
              aria-label={nextThemeLabel}
              onClick={onToggleTheme}
            >
              {theme === 'dark' ? <Sun size={16} /> : <Moon size={16} />}
            </button>
            <button
              type="button"
              className="icon-button"
              title={nextLocale.nativeName}
              aria-label={nextLocale.nativeName}
              onClick={onToggleLocale}
            >
              <Globe size={16} />
            </button>
          </div>
        </div>

        <p className="pin-hint">{t.auth.pinDesc}</p>

        <input
          className="pin-input"
          type="password"
          inputMode="numeric"
          autoComplete="one-time-code"
          maxLength={7}
          placeholder="000000"
          aria-label={t.auth.pinPlaceholder}
          value={pin}
          autoFocus
          disabled={busy || lockSec > 0}
          onInput={(e) => setPin(e.currentTarget.value.replace(/[^\d\s]/g, ''))}
        />

        {error && <p className="error-text">{lockSec > 0 ? t.auth.pinLocked(lockSec) : error}</p>}

        <button
          type="submit"
          className="button primary"
          style={{ width: '100%', marginTop: '14px' }}
          disabled={busy || lockSec > 0}
        >
          <Lock size={14} />
          {busy ? t.auth.pinVerifying : t.auth.pinSubmit}
        </button>

        <p className="hint-note">{t.auth.pinNote}</p>
      </form>
    </div>
  );
}
