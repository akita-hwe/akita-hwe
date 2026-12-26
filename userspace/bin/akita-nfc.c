/* SPDX-License-Identifier: MIT */
/*
 * akita-nfc: small raw AF_NFC generic-netlink helper (bring-up tool).
 *
 * Talks to the kernel NFC generic-netlink family directly, so it needs only
 * libc and the kernel uapi headers.  Commands:
 *
 *   akita-nfc list              list NFC devices
 *   akita-nfc up IDX            power an adapter up (NCI init)
 *   akita-nfc down IDX          power it down
 *   akita-nfc poll IDX SECONDS  poll as initiator and print target UIDs
 *
 * It never sends a firmware download.
 */
#include <errno.h>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nfc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifndef AF_NFC
#define AF_NFC 39
#endif

/* Appended to enum nfc_attrs in newer kernel headers; older uapi lacks it. */
#ifndef NFC_ATTR_TARGET_ATS
#define NFC_ATTR_TARGET_ATS 32
#endif

#define NL_BUFSIZE 4096

static int nl_fd = -1;
static unsigned int nl_seq;
static unsigned int nfc_family;
static int seen_target;
static unsigned int seen_target_idx;
static unsigned int seen_target_protos;

static struct nlattr *nla_next(const struct nlattr *nla, int *remaining)
{
	int len = NLA_ALIGN(nla->nla_len);

	*remaining -= len;
	return (struct nlattr *)((char *)nla + len);
}

static int nla_ok(const struct nlattr *nla, int remaining)
{
	return remaining >= (int)sizeof(*nla) &&
	       nla->nla_len >= sizeof(*nla) &&
	       nla->nla_len <= remaining;
}

static int nla_len(const struct nlattr *nla)
{
	return nla->nla_len - NLA_HDRLEN;
}

static void *nla_data(const struct nlattr *nla)
{
	return (char *)nla + NLA_HDRLEN;
}

static void nla_put(struct nlmsghdr *nlh, size_t maxlen, int type,
		    const void *data, size_t len)
{
	struct nlattr *nla = (struct nlattr *)((char *)nlh + NLMSG_ALIGN(nlh->nlmsg_len));
	size_t total = NLA_HDRLEN + len;
	size_t aligned = NLA_ALIGN(total);

	if (NLMSG_ALIGN(nlh->nlmsg_len) + aligned > maxlen) {
		fprintf(stderr, "netlink message too long\n");
		exit(1);
	}
	nla->nla_type = type;
	nla->nla_len = total;
	if (len)
		memcpy(nla_data(nla), data, len);
	memset((char *)nla + total, 0, aligned - total);
	nlh->nlmsg_len = NLMSG_ALIGN(nlh->nlmsg_len) + aligned;
}

static void nla_put_u32(struct nlmsghdr *nlh, size_t maxlen, int type, unsigned int val)
{
	nla_put(nlh, maxlen, type, &val, sizeof(val));
}

static int nl_send(struct nlmsghdr *nlh)
{
	struct sockaddr_nl sa = { .nl_family = AF_NETLINK };
	int ret;

	ret = sendto(nl_fd, nlh, nlh->nlmsg_len, 0, (struct sockaddr *)&sa, sizeof(sa));
	if (ret < 0)
		return -errno;
	return 0;
}

static int nl_recv_msg(char *buf, size_t bufsize, struct nlmsghdr **out)
{
	int len;

	len = recv(nl_fd, buf, bufsize, 0);
	if (len < 0)
		return -errno;
	if (len == 0)
		return -ENODATA;
	*out = (struct nlmsghdr *)buf;
	return len;
}

static int wait_ack(unsigned int seq)
{
	char buf[NL_BUFSIZE];

	for (;;) {
		struct nlmsghdr *nlh;
		int len = nl_recv_msg(buf, sizeof(buf), &nlh);

		if (len < 0)
			return len;
		if (nlh->nlmsg_seq != seq)
			continue;
		if (nlh->nlmsg_type == NLMSG_ERROR) {
			struct nlmsgerr *err = NLMSG_DATA(nlh);
			if (err->error == 0)
				return 0;
			return err->error;
		}
	}
}

static int send_genl_cmd(unsigned int cmd, unsigned int flags,
			 const unsigned int *attrs, const unsigned int *vals,
			 size_t nattrs, int ack)
{
	char buf[NL_BUFSIZE] = { 0 };
	struct nlmsghdr *nlh = (struct nlmsghdr *)buf;
	struct genlmsghdr *gh;
	unsigned int seq = ++nl_seq;
	size_t i;
	int ret;

	nlh->nlmsg_len = NLMSG_LENGTH(GENL_HDRLEN);
	nlh->nlmsg_type = nfc_family;
	nlh->nlmsg_flags = NLM_F_REQUEST | flags | (ack ? NLM_F_ACK : 0);
	nlh->nlmsg_seq = seq;
	nlh->nlmsg_pid = 0;
	gh = (struct genlmsghdr *)NLMSG_DATA(nlh);
	gh->cmd = cmd;
	gh->version = NFC_GENL_VERSION;
	for (i = 0; i < nattrs; i++)
		nla_put_u32(nlh, sizeof(buf), attrs[i], vals[i]);
	ret = nl_send(nlh);
	if (ret)
		return ret;
	if (ack)
		return wait_ack(seq);
	return 0;
}

static int resolve_family(void)
{
	char req[NL_BUFSIZE] = { 0 };
	struct nlmsghdr *nlh = (struct nlmsghdr *)req;
	struct genlmsghdr *gh;
	const char name[] = NFC_GENL_NAME;
	unsigned int seq;
	char buf[NL_BUFSIZE];

	nlh->nlmsg_len = NLMSG_LENGTH(GENL_HDRLEN);
	nlh->nlmsg_type = GENL_ID_CTRL;
	nlh->nlmsg_flags = NLM_F_REQUEST;
	nlh->nlmsg_seq = seq = ++nl_seq;
	gh = (struct genlmsghdr *)NLMSG_DATA(nlh);
	gh->cmd = CTRL_CMD_GETFAMILY;
	gh->version = 1;
	nla_put(nlh, sizeof(req), CTRL_ATTR_FAMILY_NAME, name, sizeof(name));
	if (nl_send(nlh))
		return -1;

	for (;;) {
		struct nlmsghdr *msg;
		int len = nl_recv_msg(buf, sizeof(buf), &msg);
		int rem;
		struct nlattr *a;

		if (len < 0) {
			fprintf(stderr, "genl family lookup failed: %s\n", strerror(-len));
			return -1;
		}
		if (msg->nlmsg_seq != seq)
			continue;
		if (msg->nlmsg_type == NLMSG_ERROR) {
			struct nlmsgerr *err = NLMSG_DATA(msg);
			fprintf(stderr, "genl family lookup: %s\n", strerror(-err->error));
			return -1;
		}
		if (msg->nlmsg_len < NLMSG_LENGTH(GENL_HDRLEN))
			continue;
		rem = msg->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN);
		a = (struct nlattr *)((char *)msg + NLMSG_LENGTH(GENL_HDRLEN));
		while (nla_ok(a, rem)) {
			if (a->nla_type == CTRL_ATTR_FAMILY_ID) {
				nfc_family = *(unsigned int *)nla_data(a);
				return 0;
			}
			a = nla_next(a, &rem);
		}
	}
}

static void print_protocols(unsigned int mask)
{
	static const struct { unsigned int bit; const char *name; } names[] = {
		{ NFC_PROTO_JEWEL_MASK, "Jewel" },
		{ NFC_PROTO_MIFARE_MASK, "MIFARE" },
		{ NFC_PROTO_FELICA_MASK, "Felica" },
		{ NFC_PROTO_ISO14443_MASK, "ISO14443-A" },
		{ NFC_PROTO_NFC_DEP_MASK, "NFC-DEP" },
		{ NFC_PROTO_ISO14443_B_MASK, "ISO14443-B" },
		{ NFC_PROTO_ISO15693_MASK, "ISO15693" },
	};
	size_t i;
	int first = 1;

	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		if (mask & names[i].bit) {
			printf("%s%s", first ? "" : ",", names[i].name);
			first = 0;
		}
	}
	if (first)
		printf("none");
}

static void print_bytes(const char *label, const void *data, int len)
{
	const unsigned char *p = data;
	int i;

	printf("%s=", label);
	for (i = 0; i < len; i++)
		printf("%02x", p[i]);
}

static void parse_and_print_target(struct nlmsghdr *msg)
{
	int rem = msg->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN);
	struct nlattr *a = (struct nlattr *)((char *)msg + NLMSG_LENGTH(GENL_HDRLEN));
	unsigned int idx = 0, protos = 0;
	const void *nfcid1 = NULL, *uid = NULL, *sensf = NULL, *sensb = NULL, *ats = NULL;
	int nfcid1_len = 0, uid_len = 0, sensf_len = 0, sensb_len = 0, ats_len = 0;
	unsigned int sens_res = 0;
	unsigned int sel_res = 0;

	while (a && nla_ok(a, rem)) {
		switch (a->nla_type) {
		case NFC_ATTR_TARGET_INDEX:
			if (nla_len(a) >= 4)
				memcpy(&idx, nla_data(a), 4);
			break;
		case NFC_ATTR_PROTOCOLS:
			if (nla_len(a) >= 4)
				memcpy(&protos, nla_data(a), 4);
			break;
		case NFC_ATTR_TARGET_SENS_RES:
			if (nla_len(a) >= 2)
				memcpy(&sens_res, nla_data(a), 2);
			break;
		case NFC_ATTR_TARGET_SEL_RES:
			if (nla_len(a) >= 1)
				memcpy(&sel_res, nla_data(a), 1);
			break;
		case NFC_ATTR_TARGET_NFCID1:
			nfcid1 = nla_data(a); nfcid1_len = nla_len(a); break;
		case NFC_ATTR_TARGET_ISO15693_UID:
			uid = nla_data(a); uid_len = nla_len(a); break;
		case NFC_ATTR_TARGET_SENSF_RES:
			sensf = nla_data(a); sensf_len = nla_len(a); break;
		case NFC_ATTR_TARGET_SENSB_RES:
			sensb = nla_data(a); sensb_len = nla_len(a); break;
		case NFC_ATTR_TARGET_ATS:
			ats = nla_data(a); ats_len = nla_len(a); break;
		}
		a = nla_next(a, &rem);
	}
	if (!idx && !protos && !nfcid1_len && !uid_len && !sensf_len &&
	    !sensb_len && !ats_len)
		return;
	seen_target = 1;
	seen_target_idx = idx;
	seen_target_protos = protos;
	printf("target %u: protocols=", idx);
	print_protocols(protos);
	printf(" sens_res=%04x sel_res=%02x", sens_res, sel_res);
	if (nfcid1_len) { printf(" "); print_bytes("nfcid1", nfcid1, nfcid1_len); }
	if (uid_len) { printf(" "); print_bytes("iso15693_uid", uid, uid_len); }
	if (sensf_len) { printf(" "); print_bytes("sensf_res", sensf, sensf_len); }
	if (sensb_len) { printf(" "); print_bytes("sensb_res", sensb, sensb_len); }
	if (ats_len) { printf(" "); print_bytes("ats", ats, ats_len); }
	printf("\n");
}

static int cmd_get_devices(void)
{
	char req[NL_BUFSIZE] = { 0 };
	struct nlmsghdr *nlh = (struct nlmsghdr *)req;
	struct genlmsghdr *gh;
	char buf[NL_BUFSIZE];

	nlh->nlmsg_len = NLMSG_LENGTH(GENL_HDRLEN);
	nlh->nlmsg_type = nfc_family;
	nlh->nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
	nlh->nlmsg_seq = ++nl_seq;
	gh = (struct genlmsghdr *)NLMSG_DATA(nlh);
	gh->cmd = NFC_CMD_GET_DEVICE;
	gh->version = NFC_GENL_VERSION;
	if (nl_send(nlh))
		return 1;

	for (;;) {
		struct nlmsghdr *msg;
		int len = nl_recv_msg(buf, sizeof(buf), &msg);

		if (len < 0) {
			fprintf(stderr, "get devices failed: %s\n", strerror(-len));
			return 1;
		}
		if (msg->nlmsg_seq != nlh->nlmsg_seq)
			continue;
		if (msg->nlmsg_type == NLMSG_DONE)
			return 0;
		if (msg->nlmsg_type == NLMSG_ERROR) {
			struct nlmsgerr *err = NLMSG_DATA(msg);
			if (err->error) {
				fprintf(stderr, "get devices: %s\n", strerror(-err->error));
				return 1;
			}
			continue;
		}
		if (msg->nlmsg_type != nfc_family)
			continue;
		{
			int rem = msg->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN);
			struct nlattr *a = (struct nlattr *)((char *)msg + NLMSG_LENGTH(GENL_HDRLEN));
			unsigned int idx = 0, protos = 0, powered = 0, rfmode = 0;
			const char *name = "?";
			while (a && nla_ok(a, rem)) {
				switch (a->nla_type) {
				case NFC_ATTR_DEVICE_INDEX:
					if (nla_len(a) >= 4) memcpy(&idx, nla_data(a), 4);
					break;
				case NFC_ATTR_DEVICE_NAME:
					name = nla_data(a);
					break;
				case NFC_ATTR_PROTOCOLS:
					if (nla_len(a) >= 4) memcpy(&protos, nla_data(a), 4);
					break;
				case NFC_ATTR_DEVICE_POWERED:
					break;
				case NFC_ATTR_RF_MODE:
					if (nla_len(a) >= 1) memcpy(&rfmode, nla_data(a), 1);
					break;
				}
				a = nla_next(a, &rem);
			}
			/* re-read powered with correct width */
			{
				rem = msg->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN);
				a = (struct nlattr *)((char *)msg + NLMSG_LENGTH(GENL_HDRLEN));
				while (a && nla_ok(a, rem)) {
					if (a->nla_type == NFC_ATTR_DEVICE_POWERED && nla_len(a) >= 1)
						memcpy(&powered, nla_data(a), 1);
					a = nla_next(a, &rem);
				}
			}
			printf("nfc%u %s powered=%u rf_mode=%u protocols=", idx, name, powered, rfmode);
			print_protocols(protos);
			printf("\n");
		}
	}
}

static int cmd_simple(unsigned int cmd, unsigned int idx)
{
	unsigned int attrs[] = { NFC_ATTR_DEVICE_INDEX };
	unsigned int vals[] = { idx };
	int ret;

	ret = send_genl_cmd(cmd, 0, attrs, vals, 1, 1);
	if (ret) {
		fprintf(stderr, "cmd %u: %s\n", cmd, strerror(-ret));
		return 1;
	}
	return 0;
}

static int get_targets_once(unsigned int idx, int *found)
{
	unsigned int attrs[] = { NFC_ATTR_DEVICE_INDEX };
	unsigned int vals[] = { idx };
	char buf[NL_BUFSIZE];
	unsigned int seq = ++nl_seq;
	struct nlmsghdr *nlh;
	struct genlmsghdr *gh;
	struct sockaddr_nl sa = { .nl_family = AF_NETLINK };
	unsigned char req[256] = { 0 };
	int ret;

	nlh = (struct nlmsghdr *)req;
	nlh->nlmsg_len = NLMSG_LENGTH(GENL_HDRLEN);
	nlh->nlmsg_type = nfc_family;
	nlh->nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
	nlh->nlmsg_seq = seq;
	gh = (struct genlmsghdr *)NLMSG_DATA(nlh);
	gh->cmd = NFC_CMD_GET_TARGET;
	gh->version = NFC_GENL_VERSION;
	nla_put_u32(nlh, sizeof(req), attrs[0], vals[0]);
	ret = sendto(nl_fd, nlh, nlh->nlmsg_len, 0, (struct sockaddr *)&sa, sizeof(sa));
	if (ret < 0)
		return -errno;

	*found = 0;
	for (;;) {
		struct nlmsghdr *msg;
		int len = nl_recv_msg(buf, sizeof(buf), &msg);

		if (len < 0) {
			if (len == -EAGAIN)
				return 0;
			return len;
		}
		if (msg->nlmsg_seq != seq)
			continue;
		if (msg->nlmsg_type == NLMSG_DONE)
			return 0;
		if (msg->nlmsg_type == NLMSG_ERROR) {
			struct nlmsgerr *err = NLMSG_DATA(msg);
			if (err->error)
				return err->error;
			continue;
		}
		if (msg->nlmsg_type == nfc_family) {
			parse_and_print_target(msg);
			*found = 1;
		}
	}
}

static void set_recv_timeout(int ms)
{
	struct timeval tv = { .tv_sec = ms / 1000, .tv_usec = (ms % 1000) * 1000 };
	setsockopt(nl_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
}

static int cmd_poll(unsigned int idx, double seconds, unsigned int protocols)
{
	unsigned int attrs[] = { NFC_ATTR_DEVICE_INDEX, NFC_ATTR_PROTOCOLS };
	unsigned int vals[] = { idx, protocols };
	struct timespec start, now;
	int ret, found;

	ret = send_genl_cmd(NFC_CMD_START_POLL, 0, attrs, vals, 2, 1);
	if (ret) {
		fprintf(stderr, "start poll: %s\n", strerror(-ret));
		return 1;
	}
	clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		set_recv_timeout(200);
		ret = get_targets_once(idx, &found);
		if (ret) {
			fprintf(stderr, "get target: %s\n", strerror(-ret));
			break;
		}
		if (found)
			break;
		clock_gettime(CLOCK_MONOTONIC, &now);
		double elapsed = (now.tv_sec - start.tv_sec) +
				 (now.tv_nsec - start.tv_nsec) / 1e9;
		if (elapsed >= seconds) {
			printf("no target found in %.1f s\n", seconds);
			break;
		}
	}
	/* Stop polling if we are still the polling owner. */
	{
		unsigned int aidx[] = { NFC_ATTR_DEVICE_INDEX };
		unsigned int vidx[] = { idx };
		(void)send_genl_cmd(NFC_CMD_STOP_POLL, 0, aidx, vidx, 1, 1);
	}
	return found ? 0 : 1;
}

static int wait_recv(int fd, unsigned char *buf, size_t len, int ms)
{
	struct timeval tv = { .tv_sec = ms / 1000, .tv_usec = (ms % 1000) * 1000 };
	fd_set rfds;
	int r;

	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	FD_ZERO(&rfds);
	FD_SET(fd, &rfds);
	r = select(fd + 1, &rfds, NULL, NULL, &tv);
	if (r <= 0)
		return -1;
	return recv(fd, buf, len, 0);
}

static const char *uri_prefix(unsigned char code)
{
	switch (code) {
	case 0x00: return "";
	case 0x01: return "http://www.";
	case 0x02: return "https://www.";
	case 0x03: return "http://";
	case 0x04: return "https://";
	case 0x05: return "tel:";
	case 0x06: return "mailto:";
	case 0x07: return "ftp://anonymous:anonymous@";
	case 0x08: return "ftp://ftp.";
	case 0x09: return "ftps://";
	case 0x0a: return "sftp://";
	case 0x0b: return "smb://";
	case 0x0c: return "nfs://";
	case 0x0d: return "ftp://";
	case 0x0e: return "dav://";
	case 0x0f: return "news:";
	case 0x10: return "telnet://";
	case 0x11: return "imap:";
	case 0x12: return "rtsp://";
	case 0x13: return "urn:";
	case 0x14: return "pop:";
	case 0x15: return "sip:";
	case 0x16: return "sips:";
	case 0x17: return "tftp:";
	case 0x18: return "btspp://";
	case 0x19: return "btl2cap://";
	case 0x1a: return "btgoep://";
	case 0x1b: return "tcpobex://";
	case 0x1c: return "irdaobex://";
	case 0x1d: return "file://";
	case 0x1e: return "urn:epc:id:";
	case 0x1f: return "urn:epc:tag:";
	case 0x20: return "urn:epc:pat:";
	case 0x21: return "urn:epc:raw:";
	case 0x22: return "urn:epc:";
	case 0x23: return "urn:nfc:";
	default: return NULL;
	}
}

static void parse_ndef(const unsigned char *mem, size_t len)
{
	size_t off = 16; /* Type 2 user memory starts at page 4 (offset 16) */
	size_t end = len;
	unsigned char *msg = NULL;
	size_t msg_len = 0;

	/* Find the NDEF TLV (0x03) after the capability container. */
	while (off + 2 <= end) {
		unsigned char t = mem[off++];
		size_t l;

		if (t == 0x00) continue;
		if (t == 0xFE) break;
		if (t == 0x03) {
			if (off >= end) break;
			l = mem[off++];
			if (l == 0xFF) {
				if (off + 2 > end) break;
				l = ((size_t)mem[off] << 8) | mem[off + 1];
				off += 2;
			}
			if (off + l > end) l = end - off;
			msg = (unsigned char *)mem + off;
			msg_len = l;
			break;
		}
		/* length byte for lock/control/memory TLVs */
		l = mem[off++];
		if (l == 0xFF) {
			if (off + 2 > end) break;
			l = ((size_t)mem[off] << 8) | mem[off + 1];
			off += 2;
		}
		if (off + l > end) break;
		off += l;
	}
	if (!msg) {
		printf("no NDEF TLV (0x03) found\n");
		return;
	}
	printf("NDEF message: %zu bytes: ", msg_len);
	for (size_t i = 0; i < msg_len; i++)
		printf("%02x", msg[i]);
	printf("\n");

	size_t p = 0;
	while (p + 2 <= msg_len) {
		unsigned char flags = msg[p++];
		unsigned char tnf = flags & 0x07;
		unsigned char type_len = msg[p++];
		size_t payload_len;
		unsigned char id_len = 0;
		int sr = flags & 0x10;
		int il = flags & 0x08;

		if (sr) {
			payload_len = msg[p++];
		} else {
			if (p + 4 > msg_len) break;
			payload_len = ((size_t)msg[p] << 24) | ((size_t)msg[p+1] << 16) |
				      ((size_t)msg[p+2] << 8) | msg[p+3];
			p += 4;
		}
		if (il) id_len = msg[p++];
		if (p + type_len + id_len + payload_len > msg_len) {
			printf("truncated NDEF record\n");
			break;
		}
		const unsigned char *type = msg + p;
		p += type_len;
		p += id_len;
		const unsigned char *payload = msg + p;
		p += payload_len;
		if (type_len == 1 && type[0] == 'U' && payload_len >= 1) {
			const char *pre = uri_prefix(payload[0]);
			if (pre) {
				printf("NDEF URI: %s", pre);
				fwrite(payload + 1, 1, payload_len - 1, stdout);
				printf("\n");
			} else {
				printf("NDEF URI (prefix 0x%02x): ", payload[0]);
				fwrite(payload + 1, 1, payload_len - 1, stdout);
				printf("\n");
			}
		} else if (type_len == 1 && type[0] == 'T' && payload_len >= 1) {
			unsigned char lang = payload[0] & 0x3f;
			if ((size_t)1 + lang <= payload_len) {
				printf("NDEF TEXT: ");
				fwrite(payload + 1 + lang, 1, payload_len - 1 - lang, stdout);
				printf("\n");
			}
		} else {
			printf("NDEF record tnf=%u type_len=%u payload_len=%zu", tnf, type_len, payload_len);
			if (type_len) {
				printf(" type=");
				fwrite(type, 1, type_len, stdout);
			}
			printf("\n");
		}
		if (flags & 0x40) break; /* ME */
	}
}

static int cmd_ndef(unsigned int idx, double seconds)
{
	unsigned int attrs[] = { NFC_ATTR_DEVICE_INDEX, NFC_ATTR_PROTOCOLS };
	unsigned int vals[] = { idx,
		NFC_PROTO_JEWEL_MASK | NFC_PROTO_MIFARE_MASK |
		NFC_PROTO_FELICA_MASK | NFC_PROTO_ISO14443_MASK |
		NFC_PROTO_ISO14443_B_MASK | NFC_PROTO_ISO15693_MASK |
		NFC_PROTO_NFC_DEP_MASK };
	struct timespec start, now;
	int ret, found;
	unsigned int target_idx, protos, proto;
	int fd;
	struct sockaddr_nfc sa;
	unsigned char mem[256];
	size_t mem_len = 0;
	unsigned int page;

	ret = send_genl_cmd(NFC_CMD_DEV_UP, 0, &attrs[0], &vals[0], 1, 1);
	if (ret && ret != -EALREADY) {
		fprintf(stderr, "dev up: %s\n", strerror(-ret));
		return 1;
	}
	ret = send_genl_cmd(NFC_CMD_START_POLL, 0, attrs, vals, 2, 1);
	if (ret) {
		fprintf(stderr, "start poll: %s\n", strerror(-ret));
		return 1;
	}
	clock_gettime(CLOCK_MONOTONIC, &start);
	found = 0;
	for (;;) {
		set_recv_timeout(200);
		seen_target = 0;
		ret = get_targets_once(idx, &found);
		if (ret) {
			fprintf(stderr, "get target: %s\n", strerror(-ret));
			return 1;
		}
		if (found) break;
		clock_gettime(CLOCK_MONOTONIC, &now);
		double elapsed = (now.tv_sec - start.tv_sec) +
				 (now.tv_nsec - start.tv_nsec) / 1e9;
		if (elapsed >= seconds) {
			printf("no target found in %.1f s\n", seconds);
			return 1;
		}
	}
	target_idx = seen_target_idx;
	protos = seen_target_protos;
	if (protos & NFC_PROTO_MIFARE_MASK)
		proto = NFC_PROTO_MIFARE;
	else if (protos & NFC_PROTO_ISO14443_MASK)
		proto = NFC_PROTO_ISO14443;
	else {
		printf("target protocols do not include MIFARE/ISO14443\n");
		return 1;
	}
	printf("activating target %u (protocol %u) for Type 2 read\n", target_idx, proto);

	fd = socket(AF_NFC, SOCK_SEQPACKET, NFC_SOCKPROTO_RAW);
	if (fd < 0) {
		perror("socket AF_NFC");
		return 1;
	}
	memset(&sa, 0, sizeof(sa));
	sa.sa_family = AF_NFC;
	sa.dev_idx = idx;
	sa.target_idx = target_idx;
	sa.nfc_protocol = proto;
	if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
		perror("connect AF_NFC");
		close(fd);
		return 1;
	}
	for (page = 0; page <= 60; page += 4) {
		unsigned char cmd[2] = { 0x30, (unsigned char)page };
		unsigned char rx[64];
		int n;

		if (send(fd, cmd, sizeof(cmd), 0) != (ssize_t)sizeof(cmd)) {
			perror("send READ");
			break;
		}
		n = wait_recv(fd, rx, sizeof(rx), 1000);
		if (n < 0) {
			printf("read page %u: timeout/error\n", page);
			break;
		}
		printf("page %2u:", page);
		for (int i = 0; i < n; i++)
			printf(" %02x", rx[i]);
		printf("\n");
		/* rawsock prepends a one-byte NFC header; strip it */
		unsigned char *d = rx;
		int dlen = n;
		if (n > 0 && !rx[0]) {
			d = rx + 1;
			dlen = n - 1;
		}
		if (dlen != 16) {
			printf("  unexpected read length %d\n", dlen);
			break;
		}
		if (page * 4 + 16 <= sizeof(mem)) {
			memcpy(mem + page * 4, d, 16);
			mem_len = page * 4 + 16;
		}
	}
	close(fd);
	if (mem_len > 16)
		parse_ndef(mem, mem_len);
	{
		unsigned int aidx[] = { NFC_ATTR_DEVICE_INDEX };
		unsigned int vidx[] = { idx };
		(void)send_genl_cmd(NFC_CMD_STOP_POLL, 0, aidx, vidx, 1, 1);
	}
	return 0;
}

static void usage(void)
{
	fprintf(stderr,
		"usage: akita-nfc list\n"
		"       akita-nfc up IDX\n"
		"       akita-nfc down IDX\n"
		"       akita-nfc poll IDX SECONDS [PROTOCOL_MASK]\n"
		"       akita-nfc ndef IDX SECONDS\n");
}

int main(int argc, char **argv)
{
	struct sockaddr_nl local = { .nl_family = AF_NETLINK };
	int i;
	unsigned int protos;

	protos = NFC_PROTO_JEWEL_MASK | NFC_PROTO_MIFARE_MASK |
		 NFC_PROTO_FELICA_MASK | NFC_PROTO_ISO14443_MASK |
		 NFC_PROTO_ISO14443_B_MASK | NFC_PROTO_ISO15693_MASK |
		 NFC_PROTO_NFC_DEP_MASK;

	if (argc < 2) {
		usage();
		return 2;
	}
	nl_fd = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
	if (nl_fd < 0) {
		perror("socket NETLINK_GENERIC");
		return 1;
	}
	if (bind(nl_fd, (struct sockaddr *)&local, sizeof(local)) < 0) {
		perror("bind netlink");
		return 1;
	}
	if (resolve_family() < 0)
		return 1;

	if (!strcmp(argv[1], "list"))
		return cmd_get_devices();
	if (!strcmp(argv[1], "up") && argc == 3)
		return cmd_simple(NFC_CMD_DEV_UP, atoi(argv[2]));
	if (!strcmp(argv[1], "down") && argc == 3)
		return cmd_simple(NFC_CMD_DEV_DOWN, atoi(argv[2]));
	if (!strcmp(argv[1], "ndef") && argc == 4)
		return cmd_ndef(atoi(argv[2]), atof(argv[3]));
	if (!strcmp(argv[1], "poll") && argc >= 4) {
		unsigned int idx = atoi(argv[2]);
		double secs = atof(argv[3]);
		unsigned int mask = argc >= 5 ? (unsigned int)strtoul(argv[4], NULL, 0) : protos;
		return cmd_poll(idx, secs, mask);
	}
	(void)i;
	usage();
	return 2;
}
