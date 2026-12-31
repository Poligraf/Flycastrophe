// Pandory: big cartridges stay on the card. A cartridge board's ROM (Dolphin Blue: 128 MB) took half of the box's 247 MB for good; the
// system then dropped the program's own code to make room and read it again from the card all the time (0.5 pictures a second).
// The set is unpacked once into data/<name>.rom, which is mapped: what is not in use costs no memory. Without room on the card, or for a
// set with an unusual layout, the ROM is loaded into memory as before.
// The file: 1 MB of FF for the gaps (mapped as often as needed), the ROMs one after the other, a page with the stamp.
#pragma once
#include <cerrno>
#include <cinttypes>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace romfile
{
constexpr u32 Page = 4096, Gap = 1024 * 1024;
static u8 *ready;		// for the next cartridge that is made
static u32 readySize;

static u8 *take(u32 size)
{
	if (ready == nullptr || readySize != size)
		return nullptr;
	u8 *p = ready;
	ready = nullptr;
	return p;
}

static bool putAll(int fd, const u8 *p, size_t n)
{
	while (n > 0)
	{
		const ssize_t w = write(fd, p, n);
		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0)
			return false;
		p += w;
		n -= w;
	}
	return true;
}

static bool unpack(const Game *game, const std::string& file, const char *stamp, Archive *archive, Archive *parent, LoadProgress *progress)
{
	const std::string tmp = file + ".part";
	const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0)
		return false;
	std::vector<u8> buf(Gap, 0xff);
	bool ok = putAll(fd, buf.data(), Gap), cancelled = false;
	u32 done = 0;
	for (int i = 0; ok && game->blobs[i].filename != nullptr; i++)
	{
		const auto& blob = game->blobs[i];
		if (blob.blob_type != Normal)
			continue;
		std::unique_ptr<ArchiveFile> f;
		for (Archive *a : { archive, parent })
			if (!f && a != nullptr)
				f.reset(a->OpenFileByCrc(blob.crc));
		for (Archive *a : { archive, parent })
			if (!f && a != nullptr)
				f.reset(a->OpenFile(blob.filename));
		if (!f)
		{
			ok = false;		// the usual way says which one is missing
			break;
		}
		for (u32 at = 0; ok && at < blob.length; at += Gap)
		{
			const u32 n = std::min(Gap, blob.length - at);
			const u32 got = f->Read(buf.data(), n);
			if (got < n)		// a short dump: the rest as in an empty chip
				memset(buf.data() + got, 0xff, n - got);
			ok = putAll(fd, buf.data(), n);
			done += n;
			if (progress != nullptr)
			{
				progress->label = "UNPACKING, ONLY THE FIRST TIME";
				progress->progress = (float)done / game->size;
				if (progress->cancelled) { cancelled = true; ok = false; }
			}
		}
	}
	if (ok)
	{
		std::vector<u8> last(Page, 0);
		strncpy((char *)last.data(), stamp, Page - 1);
		ok = putAll(fd, last.data(), Page) && fsync(fd) == 0;
	}
	const int err = errno;
	ok = close(fd) == 0 && ok;
	ok = ok && rename(tmp.c_str(), file.c_str()) == 0;
	if (!ok)
	{
		unlink(tmp.c_str());
		if (cancelled)
			throw LoadCancelledException();
		WARN_LOG(NAOMI, "%s: not unpacked to the card (%s), it goes into memory", game->name, strerror(err));
	}
	return ok;
}

// true: the ROMs of type Normal are in place for the cartridge that is made next
static bool prepare(const Game *game, const std::string& path, Archive *archive, Archive *parent, LoadProgress *progress)
{
	ready = nullptr;
	const char *off = getenv("PANDORY_ROMFILE");
	if (game->size < 32 * 1024 * 1024 || (off != nullptr && *off == '0') || config::GGPOEnable)
		return false;
	if (game->cart_type != AW && game->cart_type != M1 && game->cart_type != M2
			&& (game->cart_type != M4 || (game->bios != nullptr && !strcmp(game->bios, "segasp"))))
		return false;
	// whole pages, one after the other, nothing else that writes into the ROM
	u32 end = 0, bytes = 0;
	u64 sum = game->size;
	for (int i = 0; game->blobs[i].filename != nullptr; i++)
	{
		const auto& b = game->blobs[i];
		if (b.blob_type == InterleavedWord || b.blob_type == Copy)
			return false;
		if (b.blob_type != Normal)
			continue;
		if (b.offset < end || b.offset % Page != 0 || b.length % Page != 0 || b.offset + b.length > game->size)
			return false;
		end = b.offset + b.length;
		bytes += b.length;
		sum = (sum ^ b.crc) * 1099511628211ull + b.offset;
	}
	struct stat st;
	if (stat(path.c_str(), &st) != 0)
		return false;
	char stamp[256];
	snprintf(stamp, sizeof(stamp), "flycastrophe rom 1 %s %" PRIx64 " %lld", game->name, (uint64_t)sum, (long long)st.st_size);
	const std::string file = get_writable_data_path(std::string(game->name) + ".rom");
	const off_t length = (off_t)Gap + bytes + Page;

	const auto good = [&](int fd) {
		char have[256] {};
		struct stat s;
		return fstat(fd, &s) == 0 && s.st_size == length && pread(fd, have, sizeof(have) - 1, length - Page) > 0 && !strcmp(have, stamp);
	};
	int fd = open(file.c_str(), O_RDONLY);
	if (fd >= 0 && !good(fd))
	{
		close(fd);
		fd = -1;
	}
	if (fd < 0)
	{
		if (!unpack(game, file, stamp, archive, parent, progress))
			return false;
		fd = open(file.c_str(), O_RDONLY);
		if (fd < 0)
			return false;
		if (!good(fd))
		{
			close(fd);
			return false;
		}
	}
	u8 *rom = (u8 *)mmap(nullptr, game->size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	bool ok = rom != MAP_FAILED;
	const auto map = [&](u32 at, u32 n, off_t from) {	// private: a write would stay in memory and never reach the file
		ok = ok && mmap(rom + at, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, fd, from) != MAP_FAILED;
	};
	const auto fill = [&](u32 at, u32 to) {
		for (; at < to; at += Gap)
			map(at, std::min(Gap, to - at), 0);
	};
	u32 at = 0;
	off_t from = Gap;
	for (int i = 0; ok && game->blobs[i].filename != nullptr; i++)
	{
		const auto& b = game->blobs[i];
		if (b.blob_type != Normal)
			continue;
		fill(at, b.offset);
		map(b.offset, b.length, from);
		at = b.offset + b.length;
		from += b.length;
	}
	fill(at, game->size);
	close(fd);
	if (!ok)
	{
		if (rom != MAP_FAILED)
			munmap(rom, game->size);
		return false;
	}
	ready = rom;
	readySize = game->size;
	NOTICE_LOG(NAOMI, "%s: %u MB of ROM stay on the card (%s)", game->name, game->size >> 20, file.c_str());
	return true;
}
}
