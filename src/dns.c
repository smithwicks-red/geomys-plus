/*
 * dns.c - Custom DNS resolver using MacTCP
 *
 * Bypasses the broken dnrp code resource by implementing
 * DNS A-record lookups directly over port 53.
 * Tries UDP first, falls back to TCP if UDP fails.
 * Uses 1.1.1.1 (Cloudflare) as the default DNS server. Some networks
 * only let their own router answer, so when the default stays silent
 * the router and 9.9.9.9 (Quad9) are asked, too. A server the user chose
 * is the only one asked.
 *
 * Nothing here waits for the driver without a limit, and Cmd-. ends any
 * wait. A driver that never finishes a call still owns its parameter
 * block, so those live in the heap and are left behind in that case.
 */

#ifdef GEOMYS_TALKIP
#include "talkip.h"
#endif
#include <OSUtils.h>
#include <Devices.h>
#include <Memory.h>
#include <Events.h>
#include <string.h>
#include "MacTCP.h"
#include "tcp.h"
#include "dns.h"
#include "trace.h"

#define DNS_BUF_SIZE     512   /* max DNS query message */
#define DNS_TCP_MSG_MAX 1024   /* max DNS-over-TCP response we assemble */
#define DNS_UDP_BUF     4096   /* UDP stream receive buffer */
#define DNS_TCP_BUF     4096   /* TCP stream receive buffer */
#define DNS_ROUNDS         3   /* times we ask by UDP */
#define DNS_TIMEOUT        2   /* seconds per UDP read; MacTCP's minimum */
#define DNS_ROUND_TICKS  150L  /* reads until then */
#define DNS_TCP_OPEN       8   /* seconds for the TCP connection */
#define DNS_TCP_TIMEOUT    8   /* and for its answer */
#define DNS_DEFAULT  0x01010101UL
#define DNS_QUAD9    0x09090909UL
#define DNS_PORT          53
#define MAX_DNS_RECORDS   64  /* cap qdcount/ancount from response */

/* Header offsets */
#define HDR_ID         0
#define HDR_FLAGS      2
#define HDR_QDCOUNT    4
#define HDR_ANCOUNT    6
#define HDR_SIZE      12

/* Record types */
#define TYPE_A         1
#define TYPE_CNAME     5
#define CLASS_IN       1

/* Response codes (low 4 bits of flags) */
#define RCODE_OK       0
#define RCODE_NXDOMAIN 3

/* Results of dns_wait() besides what the driver says */
#define WAIT_STUCK   -30001     /* the driver still has the block */
#define WAIT_CANCEL  -30002     /* so it does here */
#define is_stuck(e)  ((e) == WAIT_STUCK || (e) == WAIT_CANCEL)

void (*dns_idle_proc)(void) = 0L;
static Boolean g_cancelled;

/*
 * Wait for a queued driver call, but never longer than the limit. Other
 * applications run and the loading picture moves. Keys are taken: Cmd-.
 * cancels, the rest are dropped.
 */
static OSErr
dns_wait(OSErr issue_err, volatile short *ioResult, long limit)
{
	unsigned long start = TickCount();
	EventRecord ev;

	/* Never queued: ioResult means nothing */
	if (issue_err != noErr && issue_err != 1)
		return issue_err;

	while (*ioResult == 1) {
		if ((long)(TickCount() - start) > limit)
			return WAIT_STUCK;
		if (WaitNextEvent(keyDownMask, &ev, 1, 0L) &&
		    (ev.modifiers & cmdKey) &&
		    (ev.message & charCodeMask) == '.')
			g_cancelled = true;
		if (g_cancelled && *ioResult == 1)
			return WAIT_CANCEL;
		if (dns_idle_proc)
			(*dns_idle_proc)();
#ifdef GEOMYS_TALKIP
		talkip_idle();	/* talkip completes async calls as it runs */
#endif
	}
	return (OSErr)*ioResult;
}

/* While giving up: no cancelling, no keys. False if still pending. */
static Boolean
dns_settle(volatile short *ioResult, long limit)
{
	unsigned long start = TickCount();
	EventRecord ev;

	while (*ioResult == 1) {
		if ((long)(TickCount() - start) > limit)
			return false;
		WaitNextEvent(0, &ev, 1, 0L);
#ifdef GEOMYS_TALKIP
		talkip_idle();
#endif
	}
	return true;
}

/*
 * Encode hostname into DNS wire format.
 * "www.example.com" -> \3www\7example\3com\0
 * Returns encoded length, or 0 on error.
 */
static short
dns_encode_name(const char *name, unsigned char *buf, short buflen)
{
	short i, len, label_start;

	len = strlen(name);
	if (len == 0 || len > 253 || len + 2 > buflen)
		return 0;

	label_start = 0;
	for (i = 0; i <= len; i++) {
		if (i == len || name[i] == '.') {
			short label_len = i - label_start;
			if (label_len == 0 || label_len > 63)
				return 0;
			*buf++ = (unsigned char)label_len;
			memcpy(buf, name + label_start, label_len);
			buf += label_len;
			label_start = i + 1;
		}
	}
	*buf = 0;
	return len + 2;
}

/*
 * Build a DNS A-record query packet.
 * Returns packet length, or 0 on error.
 */
static short
dns_build_query(const char *hostname, unsigned char *pkt, short pktlen,
    unsigned short txn_id)
{
	short name_len, total;

	if (pktlen < HDR_SIZE + 4)
		return 0;

	memset(pkt, 0, HDR_SIZE);
	pkt[HDR_ID]     = (txn_id >> 8) & 0xFF;
	pkt[HDR_ID + 1] = txn_id & 0xFF;
	pkt[HDR_FLAGS]  = 0x01;  /* RD (Recursion Desired) */

	pkt[HDR_QDCOUNT + 1] = 1;  /* one question */

	name_len = dns_encode_name(hostname, pkt + HDR_SIZE,
	    pktlen - HDR_SIZE - 4);
	if (name_len == 0)
		return 0;

	total = HDR_SIZE + name_len;
	pkt[total++] = 0;
	pkt[total++] = TYPE_A;     /* QTYPE */
	pkt[total++] = 0;
	pkt[total++] = CLASS_IN;   /* QCLASS */

	return total;
}

/*
 * Skip a DNS name in wire format (handles compression pointers).
 * Returns new offset past the name, or -1 on error.
 */
static short
dns_skip_name(const unsigned char *pkt, short pktlen, short offset)
{
	short hops = 0;
	while (offset < pktlen && hops < 128) {
		unsigned char label_len = pkt[offset];
		if (label_len == 0)
			return offset + 1;
		if ((label_len & 0xC0) == 0xC0)
			return offset + 2;  /* compression pointer */
		offset += 1 + label_len;
		hops++;
	}
	return -1;
}

/*
 * Parse DNS response and extract first A record.
 * Returns DNS_OK on success, DNS_ERR_* on failure.
 */
static short
dns_parse_response(const unsigned char *pkt, short pktlen,
    unsigned short txn_id, ip_addr *ip, unsigned long *ttl)
{
	unsigned short flags, qdcount, ancount;
	unsigned short rtype, rdlen;
	unsigned short offset;
	short skip;
	short i;

	if (pktlen < HDR_SIZE)
		return DNS_ERR_FORMAT;

	/* Verify transaction ID */
	if (((pkt[0] << 8) | pkt[1]) != txn_id)
		return DNS_ERR_FORMAT;

	flags = (pkt[HDR_FLAGS] << 8) | pkt[HDR_FLAGS + 1];

	/* Must be a response */
	if (!(flags & 0x8000))
		return DNS_ERR_FORMAT;

	/* Check RCODE */
	switch (flags & 0x0F) {
	case RCODE_OK:
		break;
	case RCODE_NXDOMAIN:
		return DNS_ERR_NXDOMAIN;
	default:
		return DNS_ERR_SERVFAIL;
	}

	qdcount = (pkt[HDR_QDCOUNT] << 8) | pkt[HDR_QDCOUNT + 1];
	ancount = (pkt[HDR_ANCOUNT] << 8) | pkt[HDR_ANCOUNT + 1];

	/* Cap record counts to prevent excessive iteration on malformed packets */
	if (qdcount > MAX_DNS_RECORDS)
		qdcount = MAX_DNS_RECORDS;
	if (ancount > MAX_DNS_RECORDS)
		ancount = MAX_DNS_RECORDS;

	if (ancount == 0)
		return DNS_ERR_NXDOMAIN;

	/* Skip question section */
	offset = HDR_SIZE;
	for (i = 0; i < qdcount; i++) {
		skip = dns_skip_name(pkt, pktlen, offset);
		if (skip < 0 || skip + 4 > pktlen)
			return DNS_ERR_FORMAT;
		offset = skip + 4;  /* QTYPE + QCLASS */
	}

	/* Scan answers for an A record */
	for (i = 0; i < ancount; i++) {
		skip = dns_skip_name(pkt, pktlen, offset);
		if (skip < 0 || skip + 10 > pktlen)
			return DNS_ERR_FORMAT;
		offset = skip;

		rtype = (pkt[offset] << 8) | pkt[offset + 1];
		/* CLASS at offset+2, TTL at offset+4 (4 bytes) */
		rdlen = (pkt[offset + 8] << 8) | pkt[offset + 9];

		if (offset + 10 + rdlen > pktlen)
			return DNS_ERR_FORMAT;

		if (rtype == TYPE_A && rdlen == 4) {
			/* Extract TTL (seconds) */
			if (ttl) {
				*ttl =
				    ((unsigned long)pkt[offset + 4] << 24) |
				    ((unsigned long)pkt[offset + 5] << 16) |
				    ((unsigned long)pkt[offset + 6] << 8) |
				    (unsigned long)pkt[offset + 7];
			}
			offset += 10;
			*ip = ((unsigned long)pkt[offset] << 24) |
			      ((unsigned long)pkt[offset + 1] << 16) |
			      ((unsigned long)pkt[offset + 2] << 8) |
			      (unsigned long)pkt[offset + 3];
			return DNS_OK;
		}

		offset += 10;

		offset += rdlen;
	}

	return DNS_ERR_NXDOMAIN;
}

extern short gIPPDriverRefNum;

/*
 * What the driver works on comes from the system heap. If the user forces
 * us to quit in the middle, the application's memory is gone at once, and
 * the driver's timer would crash the Mac when it looks at it.
 */
static Ptr
driver_ptr(long size)
{
	Ptr p = NewPtrSysClear(size);

	return p ? p : NewPtrClear(size);
}

/* ---- UDP ---- */

typedef struct {
	UDPiopb        send, rcv, end;
	wdsEntry       wds[2];
	StreamPtr      stream;
	unsigned char  query[DNS_BUF_SIZE];
	char           buf[DNS_UDP_BUF];
} DnsUdp;

static DnsUdp *g_open_udp;      /* has a stream */

static DnsUdp *
udp_open(const unsigned char *query, short query_len)
{
	DnsUdp *u = (DnsUdp *)driver_ptr(sizeof(DnsUdp));
	OSErr err;

	if (!u)
		return 0L;
	memcpy(u->query, query, query_len);
	u->wds[0].ptr = (Ptr)u->query;
	u->wds[0].length = query_len;
	err = _UDPCreate(&u->end, &u->stream, u->buf, DNS_UDP_BUF,
	    0L, 0L, 0L, true);
	err = dns_wait(err, &u->end.ioResult, 5 * 60L);
	TRACE2("dns: stream", err, 0);
	if (err != noErr) {
		if (!is_stuck(err))
			DisposePtr((Ptr)u);
		return 0L;
	}
	u->stream = u->end.udpStream;
	g_open_udp = u;
	return u;
}

/* Releasing the stream makes the driver finish what is pending. */
static void
udp_close(DnsUdp *u)
{
	OSErr err;

	if (!u)
		return;
	g_open_udp = 0L;
	err = _UDPRelease(&u->end, u->stream, 0L, 0L, true);
	if (err != noErr && err != 1)
		u->end.ioResult = err;
	if (dns_settle(&u->end.ioResult, 2 * 60L) &&
	    dns_settle(&u->send.ioResult, 60L) &&
	    dns_settle(&u->rcv.ioResult, 60L))
		DisposePtr((Ptr)u);
	else
		TRACE("dns: left a stream behind");
}

/* The application is ending, maybe by force: no event calls here. */
void
dns_quit(void)
{
	DnsUdp *u = g_open_udp;
	unsigned long start = TickCount();
	volatile short *done;

	if (!u)
		return;
	g_open_udp = 0L;
	done = &u->end.ioResult;
	if (_UDPRelease(&u->end, u->stream, 0L, 0L, true) == noErr)
		while (*done == 1 && TickCount() - start < 60)
			;
}

/* Our router's likely address: the first one on this network. 0 if
 * there is no telling. */
static ip_addr
router_address(void)
{
	struct GetAddrParamBlock pb;
	ip_addr r;

	memset(&pb, 0, sizeof(pb));
	pb.ioCRefNum = gIPPDriverRefNum;
	pb.csCode = 15;         /* ipctlGetAddr */
	if (PBControlSync((ParmBlkPtr)&pb) != noErr || !pb.ourAddress ||
	    !pb.ourNetMask || pb.ourNetMask == -1L)
		return 0;
	r = (pb.ourAddress & (ip_addr)pb.ourNetMask) | 1;
	return r == pb.ourAddress ? 0 : r;
}

/*
 * Ask the servers in ask[] (0 = none) at once and take the first good
 * answer to txn_id. A few seconds at most.
 */
static short
udp_round(DnsUdp **pu, const ip_addr ask[2], unsigned short txn_id,
    ip_addr *ip, unsigned long *ttl, ip_addr *who)
{
	DnsUdp *u = *pu;
	unsigned long start;
	short i, sent = 0, result = DNS_ERR_TIMEOUT, r;
	OSErr err;

	for (i = 0; i < 2; i++) {
		if (!ask[i])
			continue;
		err = _UDPSend(&u->send, u->stream, u->wds, ask[i], DNS_PORT,
		    0L, 0L, true);
		err = dns_wait(err, &u->send.ioResult, 3 * 60L);
		TRACE2("dns: sent, server", err, ask[i] & 0xFF);
		if (is_stuck(err))
			goto stuck;
		if (err == noErr)
			sent++;
	}
	if (!sent)
		return DNS_ERR_NETWORK;

	start = TickCount();
	while ((long)(TickCount() - start) < DNS_ROUND_TICKS) {
		err = _UDPRcv(&u->rcv, u->stream, DNS_TIMEOUT, 0L, 0L, true);
		err = dns_wait(err, &u->rcv.ioResult,
		    (DNS_TIMEOUT + 2) * 60L);
		TRACE2("dns: received", err, 0);
		if (is_stuck(err))
			goto stuck;
		if (err == commandTimeout)
			break;
		if (err != noErr)
			return DNS_ERR_NETWORK;
		/* No check of the source: NAT gateways (Snow) may rewrite
		 * it. txn_id identifies the answer. */
		r = dns_parse_response(
		    (unsigned char *)u->rcv.csParam.receive.rcvBuff,
		    u->rcv.csParam.receive.rcvBuffLen, txn_id, ip, ttl);
		*who = u->rcv.csParam.receive.remoteHost;
		(void)_UDPBfrReturn(&u->send, u->stream,
		    u->rcv.csParam.receive.rcvBuff, 0L, 0L, false);
		if (r == DNS_OK || r == DNS_ERR_NXDOMAIN)
			return r;
		if (r == DNS_ERR_SERVFAIL)
			result = r;     /* the other one may know */
	}
	return result;

stuck:
	udp_close(u);
	*pu = 0L;
	return DNS_ERR_TIMEOUT;
}

/* ---- TCP ---- */

typedef struct {
	TCPiopb        pb, end;
	wdsEntry       wds[2];
	StreamPtr      stream;
	unsigned char  send_buf[2 + DNS_BUF_SIZE];
	unsigned char  recv_buf[2 + DNS_TCP_MSG_MAX];
	char           buf[DNS_TCP_BUF];
} DnsTcp;

/*
 * DNS over TCP fallback.
 * Same wire format as UDP but with 2-byte length prefix.
 * Used when UDP fails (e.g., NAT doesn't forward UDP).
 */
static short
dns_resolve_tcp(ip_addr *ip, ip_addr dns_server,
    const unsigned char *query, short query_len, unsigned short txn_id,
    unsigned long *ttl)
{
	DnsTcp *t = (DnsTcp *)driver_ptr(sizeof(DnsTcp));
	short result = DNS_ERR_NETWORK;
	unsigned short total = 0, msg_len, got;
	unsigned long start;
	ip_addr local_ip = 0;
	tcp_port local_port = 0;
	OSErr err;

	if (!t)
		return DNS_ERR_NETWORK;
	err = _TCPCreate(&t->pb, &t->stream, t->buf, DNS_TCP_BUF,
	    0L, 0L, 0L, false);
	TRACE2("dns: tcp stream", err, 0);
	if (err != noErr) {
		DisposePtr((Ptr)t);
		return DNS_ERR_NETWORK;
	}
	err = _TCPActiveOpen(&t->pb, t->stream, dns_server, DNS_PORT,
	    &local_ip, &local_port, 0L, 0L, true);
	err = dns_wait(err, &t->pb.ioResult, DNS_TCP_OPEN * 60L);
	TRACE2("dns: tcp open", err, 0);
	if (err != noErr) {
		if (is_stuck(err))
			result = DNS_ERR_TIMEOUT;
		goto done;
	}

	/* Prepend 2-byte length to DNS query (TCP framing) */
	t->send_buf[0] = (query_len >> 8) & 0xFF;
	t->send_buf[1] = query_len & 0xFF;
	memcpy(t->send_buf + 2, query, query_len);
	t->wds[0].ptr = (Ptr)t->send_buf;
	t->wds[0].length = query_len + 2;
	err = _TCPSend(&t->pb, t->stream, t->wds, 0L, 0L, true);
	err = dns_wait(err, &t->pb.ioResult, 5 * 60L);
	if (err != noErr)
		goto done;

	/* The driver returns whatever is there, so collect until the
	 * length at the front is reached. It gives up on each read after
	 * a second. */
	result = DNS_ERR_TIMEOUT;
	start = TickCount();
	while ((long)(TickCount() - start) < DNS_TCP_TIMEOUT * 60L &&
	    total < sizeof(t->recv_buf)) {
		got = (unsigned short)(sizeof(t->recv_buf) - total);
		err = _TCPRcv(&t->pb, t->stream, (Ptr)(t->recv_buf + total),
		    &got, 0L, 0L, true);
		err = dns_wait(err, &t->pb.ioResult, 5 * 60L);
		if (err == commandTimeout)
			continue;
		if (err != noErr)
			break;
		total += t->pb.csParam.receive.rcvBuffLen;
		if (total < 2)
			continue;
		msg_len = ((unsigned short)t->recv_buf[0] << 8) |
		    t->recv_buf[1];
		if (msg_len > DNS_TCP_MSG_MAX)
			msg_len = DNS_TCP_MSG_MAX;
		if (total >= (unsigned short)(2 + msg_len)) {
			result = dns_parse_response(t->recv_buf + 2,
			    (short)msg_len, txn_id, ip, ttl);
			break;
		}
	}
	TRACE2("dns: tcp result", err, result);

done:
	/* Abort makes the driver finish what is pending */
	err = _TCPAbort(&t->end, t->stream, 0L, 0L, true);
	if (err != noErr && err != 1)
		t->end.ioResult = err;
	if (dns_settle(&t->end.ioResult, 2 * 60L)) {
		err = _TCPRelease(&t->end, t->stream, 0L, 0L, true);
		if (err != noErr && err != 1)
			t->end.ioResult = err;
		if (dns_settle(&t->end.ioResult, 2 * 60L) &&
		    dns_settle(&t->pb.ioResult, 60L)) {
			DisposePtr((Ptr)t);
			return result;
		}
	}
	TRACE("dns: left a tcp stream behind");
	return result;
}

short
dns_resolve(const char *hostname, ip_addr *ip, ip_addr dns_server,
    unsigned long *ttl)
{
	static unsigned char query[DNS_BUF_SIZE];
	static unsigned short dns_counter = 0;
	static ip_addr answered = 0;    /* stood in for the default */
	DnsUdp *u = 0L;
	ip_addr ask[2], who = 0, router = 0;
	short query_len, result = DNS_ERR_TIMEOUT, round;
	unsigned short txn_id;
	Boolean any = (dns_server == DNS_DEFAULT);

	/* TickCount is cheap (low memory global), counter
	 * with Knuth multiplicative hash guarantees
	 * uniqueness across sequential lookups. */
	txn_id = (unsigned short)((TickCount() ^
	    (unsigned long)(++dns_counter * 2654435761UL)) & 0xFFFF);
	query_len = dns_build_query(hostname, query, sizeof(query), txn_id);
	if (query_len == 0)
		return DNS_ERR_FORMAT;

	g_cancelled = false;
	if (any)
		router = router_address();
	TRACE2("dns: start; default, router", any, router & 0xFF);

	for (round = 0; round < DNS_ROUNDS && !g_cancelled; round++) {
		ask[0] = dns_server;
		ask[1] = 0;
		if (any) {
			if (round == 0)
				ask[1] = answered;
			else
				ask[1] = (round == 1 && router) ? router :
				    DNS_QUAD9;
		}
		if (!u && !(u = udp_open(query, query_len))) {
			result = DNS_ERR_NETWORK;
			break;
		}
		result = udp_round(&u, ask, txn_id, ip, ttl, &who);
		if (result == DNS_OK || result == DNS_ERR_NXDOMAIN) {
			/* Ask it right away next time */
			if (any && ask[1] && who == ask[1])
				answered = who;
			break;
		}
	}
	udp_close(u);

	/* Some NAT implementations (e.g., Snow emulator) don't
	 * forward UDP but handle TCP fine. */
	if (result == DNS_ERR_TIMEOUT && !g_cancelled) {
		result = dns_resolve_tcp(ip, dns_server, query, query_len,
		    txn_id, ttl);
		if (result == DNS_ERR_NETWORK)
			result = DNS_ERR_TIMEOUT;       /* nobody answers */
	}
	TRACE2("dns: result, cancelled", result, g_cancelled);
	return g_cancelled ? DNS_ERR_CANCELLED : result;
}
