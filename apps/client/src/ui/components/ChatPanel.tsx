import {
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type FocusEvent,
  type FormEvent,
  type KeyboardEvent,
  type MouseEvent,
  type PointerEvent,
} from 'react';
import { useHudStore, useHudStoreApi } from '../store';
import { MAX_CHAT_TEXT, filterVisibleChat } from '../social';

function isInteractiveElement(target: EventTarget | null): boolean {
  if (!(target instanceof HTMLElement)) return false;
  const tag = target.tagName;
  return (
    tag === 'INPUT' ||
    tag === 'TEXTAREA' ||
    tag === 'SELECT' ||
    tag === 'BUTTON' ||
    tag === 'A' ||
    target.isContentEditable
  );
}

export function ChatPanel() {
  const storeApi = useHudStoreApi();
  const session = useHudStore((s) => s.session);
  const locked = useHudStore((s) => s.locked);
  const chat = useHudStore((s) => s.chat);
  const mutedIds = useHudStore((s) => s.mutedIds);
  const chatOpen = useHudStore((s) => s.chatOpen);
  const chatChannel = useHudStore((s) => s.chatChannel);
  const chatFeedback = useHudStore((s) => s.chatFeedback);
  const chatRecent = useHudStore((s) => s.chatRecent);
  const openChat = useHudStore((s) => s.openChat);
  const closeChat = useHudStore((s) => s.closeChat);
  const setChatChannel = useHudStore((s) => s.setChatChannel);
  const clearChatFeedback = useHudStore((s) => s.clearChatFeedback);
  const submitChat = useHudStore((s) => s.submitChat);

  const [draft, setDraft] = useState('');
  const composerRef = useRef<HTMLFormElement | null>(null);
  const inputRef = useRef<HTMLInputElement | null>(null);
  const feedRef = useRef<HTMLUListElement | null>(null);

  const selfId = session?.selfId ?? '';
  const visibleLines = useMemo(
    () => filterVisibleChat(chat, mutedIds, selfId),
    [chat, mutedIds, selfId],
  );

  // Enter while playing opens chat and protects focus from gameplay bindings.
  useEffect(() => {
    if (!session) return undefined;

    const handleWindowKeyDown = (event: globalThis.KeyboardEvent): void => {
      if (event.defaultPrevented || event.repeat) return;
      if (event.ctrlKey || event.metaKey || event.altKey || event.shiftKey) return;
      if (event.code !== 'Enter') return;

      const state = storeApi.getState();
      if (!state.session || !state.ready || state.error || state.fitting) return;
      if (state.settingsOpen || state.rosterOpen || state.joinOpen || state.chatOpen) return;
      if (!state.locked) return;
      if (isInteractiveElement(event.target)) return;

      event.preventDefault();
      event.stopPropagation();
      state.openChat(true);
    };

    window.addEventListener('keydown', handleWindowKeyDown, { capture: true });
    return () => {
      window.removeEventListener('keydown', handleWindowKeyDown, { capture: true });
    };
  }, [session, storeApi]);

  // Focus the chat input synchronously whenever chat typing mode activates.
  useLayoutEffect(() => {
    if (!chatOpen) return;
    const input = inputRef.current;
    if (input && document.activeElement !== input) {
      input.focus({ preventScroll: true });
    }
  }, [chatOpen]);

  // Keep the newest chat line in view.
  useEffect(() => {
    const feed = feedRef.current;
    if (!feed) return;
    feed.scrollTop = feed.scrollHeight;
  }, [visibleLines.length, chatOpen, locked]);

  if (!session) return null;

  const showComposer = chatOpen || !locked;
  const showFeed = visibleLines.length > 0 && (chatOpen || !locked || chatRecent);
  const showFeedback = Boolean(chatFeedback) && showComposer;
  const hasParty = Boolean(session.party);
  const isOnline = session.phase === 'online';

  const stopBubble = (event: PointerEvent | MouseEvent): void => {
    event.stopPropagation();
  };

  const handleSubmit = (event: FormEvent<HTMLFormElement>): void => {
    event.preventDefault();
    event.stopPropagation();
    const outcome = submitChat(draft);
    if (outcome.clearInput) {
      setDraft('');
    }
    if (!outcome.keepOpen) {
      inputRef.current?.blur();
    } else {
      inputRef.current?.focus({ preventScroll: true });
    }
  };

  const handleInputKeyDown = (event: KeyboardEvent<HTMLInputElement>): void => {
    // Allow browser/system shortcuts without swallowing them, while never leaking to gameplay.
    event.stopPropagation();

    if (event.key === 'Escape') {
      event.preventDefault();
      // Escape leaves a free cursor. Only an explicit play gesture recaptures it.
      closeChat(false);
      inputRef.current?.blur();
      return;
    }

    if (event.key === 'Enter' && !event.ctrlKey && !event.metaKey && !event.altKey) {
      // Form onSubmit handles sending cleanly; stop propagation protects window listeners.
      event.stopPropagation();
    }
  };

  const handleInputKeyUp = (event: KeyboardEvent<HTMLInputElement>): void => {
    event.stopPropagation();
  };

  const handleComposerBlur = (event: FocusEvent<HTMLFormElement>): void => {
    const nextFocus = event.relatedTarget as Node | null;
    if (nextFocus && composerRef.current?.contains(nextFocus)) return;
    if (storeApi.getState().chatOpen) {
      closeChat(false);
    }
  };

  const handleToggleChannel = (event: MouseEvent<HTMLButtonElement>): void => {
    event.stopPropagation();
    const nextChannel = chatChannel === 'say' ? 'party' : 'say';
    setChatChannel(nextChannel);
    inputRef.current?.focus({ preventScroll: true });
  };

  return (
    <section
      aria-label="Chat"
      className="pointer-events-none fixed bottom-[68px] left-5 z-20 flex w-[348px] max-w-[calc(100vw-2.5rem)] flex-col gap-1.5 md:bottom-[74px] md:left-6"
    >
      {visibleLines.length > 0 && (
        <ul
          ref={feedRef}
          aria-live="polite"
          aria-relevant="additions"
          onPointerDown={showComposer ? stopBubble : undefined}
          onMouseDown={showComposer ? stopBubble : undefined}
          className={`calyx-chat-feed flex max-h-[168px] flex-col gap-1 overflow-y-auto rounded-xl px-2.5 py-2 text-[12px] leading-[1.38] transition-opacity duration-300 ${
            showComposer
              ? 'calyx-scrim pointer-events-auto border border-[#f5efe4]/12 opacity-100'
              : showFeed
                ? 'calyx-chat-ambient pointer-events-none opacity-100'
                : 'calyx-chat-faded pointer-events-none'
          }`}
        >
          {visibleLines.map((line) => {
            const isParty = line.channel === 'party';
            const isSelf = line.from === selfId;
            return (
              <li
                key={line.id}
                data-chat-line=""
                data-channel={line.channel}
                className="calyx-text-shadow break-words"
              >
                <span
                  className={`mr-1.5 inline-block rounded px-1 py-[0.5px] text-[9.5px] font-semibold tracking-[0.06em] uppercase align-[0.5px] ${
                    isParty
                      ? 'bg-[#216c67]/65 text-[#9bf5ec]'
                      : 'bg-[#f5efe4]/10 text-[#dfd2bc]/85'
                  }`}
                >
                  {isParty ? 'Party' : 'Say'}
                </span>
                <span
                  className={`font-semibold ${
                    isParty
                      ? 'text-[#89f0e6]'
                      : isSelf
                        ? 'text-[#f3cf88]'
                        : 'text-[#f7f0e2]'
                  }`}
                >
                  {line.name}
                </span>
                <span className="text-[#d9cbb5]/75">: </span>
                <span className="text-[#f5efe4]/95">{line.text}</span>
              </li>
            );
          })}
        </ul>
      )}

      {showFeedback && (
        <p
          aria-live="polite"
          className="calyx-scrim calyx-text-shadow rounded-lg border border-[#d9b26f]/42 px-2.5 py-1.5 text-[11px] leading-snug text-[#f5dfb8]"
        >
          {chatFeedback}
        </p>
      )}

      {showComposer && (
        <form
          ref={composerRef}
          onSubmit={handleSubmit}
          onBlur={handleComposerBlur}
          onPointerDown={stopBubble}
          onMouseDown={stopBubble}
          onClick={stopBubble}
          className={`calyx-scrim pointer-events-auto flex items-center gap-1.5 rounded-xl border px-2 py-1.5 transition-colors ${
            chatOpen
              ? 'border-[#4fd1c5]/55 bg-[#0a161d]/82'
              : 'border-[#f5efe4]/16 hover:border-[#d9b26f]/45'
          }`}
        >
          <button
            type="button"
            onMouseDown={(event) => {
              event.preventDefault();
              event.stopPropagation();
            }}
            onClick={handleToggleChannel}
            title={
              hasParty
                ? `Active channel: /${chatChannel}. Click to switch.`
                : 'Active channel: /say. Join with ?party=Name for /party chat.'
            }
            className={`shrink-0 cursor-pointer rounded-md border px-2 py-1 text-[10.5px] font-semibold tracking-[0.06em] uppercase transition-colors ${
              chatChannel === 'party'
                ? 'border-[#4fd1c5]/55 bg-[#20716b]/45 text-[#98f5ec]'
                : 'border-[#d9b26f]/35 bg-[#122029]/75 text-[#ebd8b6] hover:border-[#d9b26f]/70'
            }`}
          >
            /{chatChannel}
          </button>

          <input
            ref={inputRef}
            type="text"
            aria-label="Chat message"
            value={draft}
            maxLength={MAX_CHAT_TEXT}
            autoComplete="off"
            placeholder={
              !isOnline
                ? 'Waiting for connection…'
                : chatChannel === 'party'
                  ? 'Party message…'
                  : 'Message (/say, /party)…'
            }
            onFocus={() => {
              if (!storeApi.getState().chatOpen) {
                openChat(false);
              }
            }}
            onChange={(event) => {
              setDraft(event.target.value);
              if (chatFeedback) clearChatFeedback();
            }}
            onKeyDown={handleInputKeyDown}
            onKeyUp={handleInputKeyUp}
            className="calyx-chat-input min-w-0 flex-1 bg-transparent px-1 py-0.5 text-[12.5px] text-[#f7f2e8] placeholder-[#cfc3ae]/58 focus:outline-none"
          />

          <button
            type="submit"
            onMouseDown={(event) => {
              event.preventDefault();
              event.stopPropagation();
            }}
            className="shrink-0 cursor-pointer rounded-md border border-[#f5efe4]/16 bg-[#13232c]/70 px-2 py-1 text-[10.5px] font-semibold tracking-[0.06em] text-[#f2e8d7] uppercase transition-colors hover:border-[#4fd1c5]/60 hover:bg-[#1e3d42]/80"
          >
            Send
          </button>
        </form>
      )}
    </section>
  );
}
