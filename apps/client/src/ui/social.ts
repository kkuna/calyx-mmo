import {
  CHAT_LIMIT,
  NAME_LIMIT,
  chatText,
  guestName,
  hasDisallowedText,
  partyName,
  type ChatChannel,
  type ChatLine,
  type Member,
  type Phase,
} from '@calyx/shared/protocol';

export const MAX_CHAT_LINES = 60;
export const MAX_GUEST_NAME = NAME_LIMIT;
export const MAX_PARTY_NAME = NAME_LIMIT;
export const MAX_CHAT_TEXT = CHAT_LIMIT;
export const CHAT_INACTIVE_MS = 10_000;
export const CHAT_AFTER_CLOSE_MS = 6_000;

export {
  CHAT_LIMIT,
  NAME_LIMIT,
  chatText,
  guestName,
  hasDisallowedText,
  partyName,
  guestName as sanitizeGuestName,
  partyName as sanitizePartyName,
  chatText as sanitizeChatText,
};

export type ChatParseResult =
  | { kind: 'empty' }
  | { kind: 'switch'; channel: ChatChannel }
  | { kind: 'send'; channel: ChatChannel; text: string }
  | { kind: 'error'; message: string };

export function parseChatSubmission(
  rawInput: string,
  activeChannel: ChatChannel,
  party: string,
): ChatParseResult {
  if (hasDisallowedText(rawInput)) {
    return {
      kind: 'error',
      message: 'Use single-line plain text without control characters.',
    };
  }

  const trimmed = rawInput.trim();
  if (!trimmed) {
    return { kind: 'empty' };
  }

  if (trimmed.startsWith('/')) {
    const match = /^\/([a-zA-Z]+)(?:\s+([\s\S]*))?$/.exec(trimmed);
    if (!match) {
      return {
        kind: 'error',
        message: 'Use /say or /party to choose a chat channel.',
      };
    }

    const command = match[1].toLowerCase();
    const rawBody = match[2] ?? '';
    const hasBody = rawBody.trim().length > 0;

    if (command === 'say') {
      if (!hasBody) return { kind: 'switch', channel: 'say' };
      const text = chatText(rawBody);
      if (!text) {
        return { kind: 'error', message: `Messages are limited to ${CHAT_LIMIT} characters.` };
      }
      return { kind: 'send', channel: 'say', text };
    }

    if (command === 'party') {
      if (!party) {
        return {
          kind: 'error',
          message: 'Not in a party. Join with ?party=Name to use /party chat.',
        };
      }
      if (!hasBody) return { kind: 'switch', channel: 'party' };
      const text = chatText(rawBody);
      if (!text) {
        return { kind: 'error', message: `Messages are limited to ${CHAT_LIMIT} characters.` };
      }
      return { kind: 'send', channel: 'party', text };
    }

    return {
      kind: 'error',
      message: 'Unknown command. Use /say or /party.',
    };
  }

  if (activeChannel === 'party' && !party) {
    return {
      kind: 'error',
      message: 'Not in a party. Switch to /say or join with ?party=Name.',
    };
  }
  const text = chatText(trimmed);
  if (!text) {
    return { kind: 'error', message: `Messages are limited to ${CHAT_LIMIT} characters.` };
  }
  return { kind: 'send', channel: activeChannel, text };
}

export function buildGuestUrl(currentHref: string, guest: string, party = ''): string | null {
  const cleanGuest = guestName(guest);
  if (!cleanGuest) return null;

  const trimmedParty = party.trim();
  const cleanParty = trimmedParty ? partyName(trimmedParty) : '';
  if (trimmedParty && !cleanParty) return null;

  const url = new URL(currentHref);
  url.searchParams.set('guest', cleanGuest);
  if (cleanParty) {
    url.searchParams.set('party', cleanParty);
  } else {
    url.searchParams.delete('party');
  }
  return url.toString();
}

export function capChatLines(lines: readonly ChatLine[]): readonly ChatLine[] {
  if (lines.length <= MAX_CHAT_LINES) return lines;
  return lines.slice(lines.length - MAX_CHAT_LINES);
}

export function filterVisibleChat(
  lines: readonly ChatLine[],
  mutedIds: ReadonlySet<string>,
  selfId: string,
): ChatLine[] {
  const capped = capChatLines(lines);
  if (mutedIds.size === 0) return capped as ChatLine[];
  return capped.filter((line) => line.from === selfId || !mutedIds.has(line.from));
}

export function sortMembers(members: readonly Member[], selfId: string): Member[] {
  return [...members].sort((a, b) => {
    if (a.id === selfId && b.id !== selfId) return -1;
    if (b.id === selfId && a.id !== selfId) return 1;
    if (a.online !== b.online) return a.online ? -1 : 1;
    const byName = a.name.localeCompare(b.name, undefined, { sensitivity: 'base' });
    return byName !== 0 ? byName : a.id.localeCompare(b.id);
  });
}

export const PHASE_LABEL: Record<Phase, string> = {
  connecting: 'Connecting',
  online: 'Online',
  reconnecting: 'Reconnecting',
  disconnected: 'Disconnected',
};
