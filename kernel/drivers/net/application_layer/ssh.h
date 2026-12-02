/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef SSH_H
#define SSH_H

#include <stdint.h>
#include <stddef.h>

/* This file is step one of SSH transport (RFC 4253): the version
   exchange (section 4.2) and the binary packet protocol's framing
   rules (section 6) in their unencrypted form - the form every SSH
   connection actually starts in, since key exchange itself has to
   happen before there's a cipher to encrypt packets with. KEX
   (curve25519-sha256), the transport cipher
   (chacha20-poly1305@openssh.com, which has its own packet-length
   handling on top of this framing - see the note on
   ssh_pack_plain()), and everything above transport (auth, channels)
   come after this. */

#define SSH_IDENT_STRING "SSH-2.0-GannetOS_1.0\r\n" /* RFC 4253 section 4.2: SSH-protoversion-softwareversion */
#define SSH_MAX_IDENT_LINE 255 /* RFC 4253 section 4.2 hard limit, CR and LF included */

/* Scans one line out of buf (which holds len bytes received so far,
   not yet a complete line). A line is anything up to and including
   an LF - RFC 4253 requires a preceding CR too, but real servers are
   inconsistent about it, so this accepts a bare LF as most clients
   do. Before the real "SSH-..." identification line, a server MAY
   send other lines to be displayed to the user (RFC 4253 section
   4.2) - is_ident_line reports whether the line found is the actual
   identification line (starts with "SSH-") or one of those to be
   skipped. Returns the line length including its terminator, or 0 if
   no complete line is in buf yet (caller should read more and retry)
   or -1 if a line exceeded SSH_MAX_IDENT_LINE without terminating
   (malformed peer - the connection should be abandoned, not read
   forever waiting for a line that will never end). */
int ssh_scan_ident_line(const uint8_t *buf, size_t len, int *is_ident_line);

/* Fills out_buf[0..len) with unpredictable bytes for packet padding.
   RFC 4253 section 6 says padding SHOULD be random so a fixed or
   counting pattern doesn't leak packet-length information via
   compression side channels; the actual entropy source is supplied
   by the caller (ssh.c has no opinion on what GannetOS's RNG ends up
   being) rather than hardcoded here. */
typedef void (*ssh_random_fill_fn)(uint8_t *out_buf, size_t len);

/* Frames payload (payload_len bytes) into the unencrypted binary
   packet format: packet_length || padding_length || payload ||
   random_padding, with no mac field (mac is only ever present once a
   MAC or AEAD cipher has been negotiated - never true yet at this
   point in the handshake). block_size is the cipher block size
   currently in effect (8 before any cipher is negotiated, per RFC
   4253 section 6). Writes the framed packet to out_buf (out_buf_len
   bytes available) and returns the number of bytes written, or 0 if
   out_buf_len is too small or payload_len is too large to fit any
   valid framing.
   This does NOT cover chacha20-poly1305@openssh.com's on-the-wire
   format once that cipher is in use: OpenSSH's construction encrypts
   the 4-byte packet_length field itself with a separate keystream
   derived from a second key, and authenticates the whole packet with
   one Poly1305 tag instead of a separate MAC field - genuinely a
   different layout, not just this framing plus AEAD tacked on. That
   belongs in its own function once KEX can actually produce keys. */
size_t ssh_pack_plain(const uint8_t *payload, size_t payload_len,
                       uint8_t *out_buf, size_t out_buf_len,
                       size_t block_size, ssh_random_fill_fn random_fill);

/* Reverses ssh_pack_plain(): given a complete framed packet in
   packet_buf (packet_buf_len bytes, no mac field - see
   ssh_pack_plain()'s note on why that's the right shape for this
   unencrypted phase), validates the framing against RFC 4253 section
   6 (padding_length in [4,255], total length a multiple of
   max(block_size,8), matching declared vs actual length) and returns
   a pointer to the payload within packet_buf (no copy) plus its
   length via *payload_len. Returns NULL (and leaves *payload_len
   untouched) if the framing is invalid - the packet must be rejected
   and the connection dropped, not retried, since a length mismatch
   here means transport-level desync, not a recoverable application
   error. */
const uint8_t *ssh_unpack_plain(const uint8_t *packet_buf, size_t packet_buf_len,
                                 size_t block_size, size_t *payload_len);

/* RFC 4251 section 5 wire primitives that every SSH message above
   this layer is built from - KEXINIT's algorithm name-lists, the
   ECDH KEX messages' public keys and signatures, and eventually
   auth/channel messages all reduce to these two encodings. */

/* string = uint32 length (big-endian) + that many raw bytes, no NUL
   terminator - data may contain any byte value, including embedded
   NULs (a signature blob, for instance). Writes to out_buf (out_buf_len
   bytes available) and returns the number of bytes written, or 0 if
   it wouldn't fit. */
size_t ssh_encode_string(uint8_t *out_buf, size_t out_buf_len, const uint8_t *data, size_t data_len);

/* Reverses ssh_encode_string(): reads one string field starting at
   buf (buf_len bytes available), writes its content length to
   out_len and the total bytes consumed (4 + the content length) to
   consumed, and returns a pointer to the content within buf (no
   copy). Returns NULL (leaving out_len/consumed untouched) if buf_len is too
   small to even hold the length prefix, or if the declared length
   would run past buf_len - the caller must reject the message
   outright in that case, not guess at a shorter length. */
const uint8_t *ssh_decode_string(const uint8_t *buf, size_t buf_len, size_t *out_len, size_t *consumed);

/* mpint = an SSH string encoding of a two's-complement signed
   integer, most significant byte first. Every value this kernel
   will ever encode this way (KEX shared secrets) is conceptually
   unsigned, so this handles that specific case: it strips leading
   0x00 bytes from data down to the minimal representation, then
   prepends one 0x00 byte if the remaining high bit is set (without
   that, a secret whose top byte happens to be >= 0x80 would decode
   on the other end as a negative number, silently corrupting the
   exchange hash - not encoding one's own secrets is a common source
   of superficially-working KEX implementations that fail against
   real peers only on some fraction of random secrets). An all-zero
   input encodes as a zero-length mpint (value 0), not a single 0x00
   content byte. Writes to out_buf and returns bytes written, or 0 if
   it wouldn't fit. */
size_t ssh_encode_mpint_unsigned(uint8_t *out_buf, size_t out_buf_len, const uint8_t *data, size_t data_len);

/* RFC 4253 section 7.1: SSH_MSG_KEXINIT, the very first message each
   side sends once the version exchange is done - a 16-byte random
   cookie followed by ten comma-separated algorithm name-lists (each
   just an ssh_encode_string() of the joined names - RFC 4251 section
   5 defines a name-list as nothing more than that) and two trailing
   fields. Both sides send one independently and unauthenticated -
   this is negotiation, not yet anything security-relevant, which is
   exactly why it's safe for this kernel to send one before any
   signature verification exists to check what comes back. */
#define SSH_MSG_KEXINIT 20

/* The ten name-lists this kernel offers, grouped for
   ssh_build_kexinit() - see RFC 4253 section 7.1 for the exact order
   they go on the wire in, which this struct's field order matches. */
struct ssh_kexinit_lists
{
    const char *kex_algorithms;
    const char *server_host_key_algorithms;
    const char *encryption_algorithms_client_to_server;
    const char *encryption_algorithms_server_to_client;
    const char *mac_algorithms_client_to_server;
    const char *mac_algorithms_server_to_client;
    const char *compression_algorithms_client_to_server;
    const char *compression_algorithms_server_to_client;
    const char *languages_client_to_server;
    const char *languages_server_to_client;
};

/* Builds an SSH_MSG_KEXINIT payload (message type byte + cookie + ten
   name-lists + first_kex_packet_follows + reserved) - this is the
   PAYLOAD only, not yet framed into a packet; pass the result to
   ssh_pack_plain() (or, once a cipher is negotiated, whatever framing
   function ends up handling that) to actually send it. cookie must
   be 16 bytes of real entropy (RFC 4253 section 7.1 - it exists to
   stop a passive observer from recognising repeated key exchanges by
   their otherwise-identical KEXINIT payloads); this function does not
   generate it, matching ssh_pack_plain()'s random_fill design of
   leaving entropy sourcing to the caller. Writes to out_buf and
   returns the number of bytes written, or 0 if it wouldn't fit. */
size_t ssh_build_kexinit(const uint8_t cookie[16], const struct ssh_kexinit_lists *lists,
                          int first_kex_packet_follows, uint8_t *out_buf, size_t out_buf_len);

/* One decoded name-list field from a parsed KEXINIT: data/len point
   directly into the buffer ssh_parse_kexinit() was given (no copy),
   so they're only valid as long as that buffer is. Deliberately not
   NUL-terminated C strings - a name-list off the wire is untrusted
   bytes, not yet validated as even being printable ASCII, and
   whatever eventually parses a comma-separated list of names out of
   this needs to bound its own scan by len rather than trust a
   terminator. */
struct ssh_kexinit_field
{
    const uint8_t *data;
    size_t len;
};

struct ssh_kexinit_parsed
{
    uint8_t cookie[16];
    struct ssh_kexinit_field kex_algorithms;
    struct ssh_kexinit_field server_host_key_algorithms;
    struct ssh_kexinit_field encryption_algorithms_client_to_server;
    struct ssh_kexinit_field encryption_algorithms_server_to_client;
    struct ssh_kexinit_field mac_algorithms_client_to_server;
    struct ssh_kexinit_field mac_algorithms_server_to_client;
    struct ssh_kexinit_field compression_algorithms_client_to_server;
    struct ssh_kexinit_field compression_algorithms_server_to_client;
    struct ssh_kexinit_field languages_client_to_server;
    struct ssh_kexinit_field languages_server_to_client;
    int first_kex_packet_follows;
};

/* Parses a KEXINIT payload (payload[0] must be SSH_MSG_KEXINIT) into
   out. Returns 1 on success, 0 if payload is too short at any point
   or payload[0] isn't SSH_MSG_KEXINIT - the caller must reject the
   connection on failure, not guess at partial fields. */
int ssh_parse_kexinit(const uint8_t *payload, size_t payload_len, struct ssh_kexinit_parsed *out);

/* ssh_handshake_probe(): connects out to remote_ip:port, performs
   the version exchange, and does one full KEXINIT round trip (sends
   this kernel's own KEXINIT, receives and parses the peer's) - then
   closes the connection. This is transport-layer plumbing ONLY. It
   deliberately stops here: no ECDH key exchange, no derived keys, no
   authentication, and therefore no actual encrypted session. Sending
   a KEXINIT this early is still safe without any of that - it's
   unauthenticated negotiation, the same on both sides, not something
   that commits either party to trusting the other yet.
   Same design as http_get(): all the protocol logic lives here in
   the kernel, behind one syscall - apps/ssh.c is a thin CLI wrapper
   around this, not a reimplementation of it, matching how apps/fetch.c
   relates to http_get(). */

#define SSH_PROBE_OK               0
#define SSH_PROBE_ERR_CONNECT     -1
#define SSH_PROBE_ERR_NO_IDENT    -2 /* peer never sent a valid "SSH-" identification line before this gave up */
#define SSH_PROBE_ERR_KEXINIT_SEND -3
#define SSH_PROBE_ERR_KEXINIT_RECV -4 /* no valid KEXINIT arrived back before this gave up, or it failed to parse */

#define SSH_PROBE_IDENT_MAX 256 /* generous headroom over SSH_MAX_IDENT_LINE - this is where the line gets SAVED (minus its CRLF), not where it's read */
#define SSH_PROBE_ALG_MAX   64  /* enough for "curve25519-sha256" and friends; a peer offering a longer list here just gets it truncated for display */

struct ssh_probe_result
{
    char peer_ident[SSH_PROBE_IDENT_MAX];         /* the peer's own "SSH-2.0-..." line, CRLF stripped, NUL-terminated */
    char peer_kex_algorithms[SSH_PROBE_ALG_MAX];  /* the peer's kex_algorithms name-list verbatim, truncated if longer than this buffer, NUL-terminated */
};

/* Returns SSH_PROBE_OK on a clean round trip (out is filled with
   whatever was received either way, even on later steps' failure -
   check the return value, not whether out looks empty), or one of
   the SSH_PROBE_ERR_* codes above. */
int ssh_handshake_probe(uint32_t remote_ip, uint16_t port, struct ssh_probe_result *out);

#endif