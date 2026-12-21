import { useEffect, useMemo, useState } from 'preact/hooks';
import { formatBytes, type Messages } from '../i18n';
import { convertText, decodeSample, encodings, inspectText, type SourceEncoding, type TextSample } from '../utils/textEncode';
import type { PreparedFile } from '../utils/browser';
import { Modal } from './UiPrimitives';

interface Review {
  file: File;
  index: number;
  total: number;
  resolve: (result: PreparedFile | null) => void;
}

export function useTextReview(t: Messages) {
  const [review, setReview] = useState<Review | null>(null);
  function prepare(file: File, index: number, total: number) {
    return new Promise<PreparedFile | null>((resolve) => {
      setReview({ file, index, total, resolve });
    });
  }
  return {
    prepare,
    dialog: review && (
      <TextReview key={review.index} t={t} review={review} finish={(result) => {
        setReview(null);
        review.resolve(result);
      }} />
    ),
  };
}

function TextReview({ t, review, finish }: {
  t: Messages;
  review: Review;
  finish: (result: PreparedFile | null) => void;
}) {
  const { file, index, total } = review;
  const [sample, setSample] = useState<TextSample>();
  const [choice, setChoice] = useState<SourceEncoding | 'auto' | 'raw'>('auto');
  const [failed, setFailed] = useState(false);
  const [busy, setBusy] = useState(false);
  const [controller] = useState(() => new AbortController());

  useEffect(() => {
    inspectText(file).then(setSample, () => setFailed(true));
    return () => {
      controller.abort();
      review.resolve(null);
    };
  }, [review]);

  const source = choice === 'auto' ? sample?.encoding : choice === 'raw' ? undefined : choice;
  const preview = useMemo(() => {
    if (!sample || !source) return null;
    return decodeSample(sample, source)?.slice(0, 1500).replace(/[\uD800-\uDBFF]$/, '') ?? null;
  }, [sample, source]);
  const raw = choice === 'raw';
  const warning = failed ? t.txtFailed :
    choice === 'auto' && sample?.evidence === 'unsupported' ? t.txtUnsupported :
    choice === 'auto' && sample?.evidence === 'binary' ? t.txtBinary :
    sample && preview === null ? t.txtInvalid : '';
  const detected = sample?.encoding && (sample.evidence === 'bom' ? 'BOM' : t.txtLikely);

  async function confirm() {
    if (raw) return finish({ file, source: '' });
    if (!source || busy || warning) return;
    setBusy(true);
    try {
      const output = await convertText(file, source, controller.signal);
      if (!controller.signal.aborted) finish({ file: output, source });
    } catch {
      if (!controller.signal.aborted) {
        setBusy(false);
        setFailed(true);
      }
    }
  }

  return (
    <Modal open wide title={t.txtTitle} ariaClose={t.ariaClose} onClose={() => finish(null)}>
      <div class="txt-review stack">
        <div class="queue-info">
          {total > 1 && <span class="pill mono">{index}/{total}</span>}
          <strong class="truncate" title={file.name}>{file.name}</strong>
          <span class="muted small mono">{formatBytes(file.size)}</span>
        </div>
        <label class="stack-sm">
          <span class="small">{t.txtSource}</span>
          <select value={choice} disabled={busy} onChange={(e) => {
            setChoice(e.currentTarget.value as typeof choice);
            setFailed(!sample);
          }}>
            <option value="auto">{t.txtAuto}{detected && ` - ${sample?.encoding} (${detected})`}</option>
            {encodings.map((enc) => <option value={enc} key={enc}>{enc}</option>)}
            <option value="raw">{t.txtOriginal}</option>
          </select>
        </label>
        {raw ? <div class="muted small">{t.txtOriginal}</div> : warning ? (
          <div class="txt-warning" role="alert">{warning}</div>
        ) : (
          <div class="stack-sm">
            <div class="small muted">{t.txtPreview}</div>
            <pre class="preview-box">{preview === null ? '...' : preview || t.txtEmpty}</pre>
          </div>
        )}
        <div class="action-row">
          <button type="button" class="btn-outline" onClick={() => finish(null)}>{t.fmCancel}</button>
          <button type="button" class="btn-primary" disabled={busy || (!raw && (preview === null || !!warning))} onClick={confirm}>
            {busy ? t.txtConverting : index < total ? t.txtNext : t.uploadBtn}
          </button>
        </div>
      </div>
    </Modal>
  );
}
