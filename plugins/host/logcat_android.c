// Sends fd 1 and fd 2 to logcat under CogLog, stdout at INFO and stderr at
// WARN, as docs/design.md's "Android: the entry point and logs" says. It is C
// in a file of its own, with no //export beside it: cgo compiles the preamble
// of a Go file with //export twice, which would run the constructor twice.

#include <android/log.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// logPieceSize is the most bytes one logcat entry carries: logcat drops what
// goes past about 4 KB, so a longer line is sent in pieces.
#define logPieceSize 4000

// logStream is one redirected stream: the priority its lines take, and its
// line read so far, with room for the end the thread writes after it.
typedef struct {
	int priority;
	size_t length;
	char line[logPieceSize + 1];
} logStream;

// logStreams are stdout's and stderr's.
static logStream logStreams[2] = {{.priority = ANDROID_LOG_INFO}, {.priority = ANDROID_LOG_WARN}};

// logPipes are the pipes' ends the thread reads, stdout's and stderr's, each
// -1 once its stream closes.
static struct pollfd logPipes[2] = {{.fd = -1, .events = POLLIN}, {.fd = -1, .events = POLLIN}};

// sendLogLine writes the first length bytes of the stream's line to logcat,
// and keeps the rest for its next entry. It ends the piece in place for
// __android_log_write, and puts the overwritten byte back:
// __android_log_print, which could take a length, cuts entries at 1023 bytes.
static void sendLogLine(logStream* stream, size_t length) {
	char overwritten = stream->line[length];
	stream->line[length] = '\0';
	__android_log_write(stream->priority, "CogLog", stream->line);
	stream->line[length] = overwritten;
	memmove(stream->line, stream->line + length, stream->length - length);
	stream->length -= length;
}

// takeLogBytes adds count bytes read from the stream to its line, sending
// each line its newline ends, and each logPieceSize bytes of a longer one,
// cut before a UTF-8 character split across two pieces.
static void takeLogBytes(logStream* stream, const char* bytes, size_t count) {
	for (size_t i = 0; i < count; i++) {
		unsigned char byte = (unsigned char)bytes[i];
		if (byte == '\n') {
			sendLogLine(stream, stream->length);
			continue;
		}
		if (stream->length == logPieceSize) {
			size_t pieceLength = stream->length;
			if ((byte & 0xC0) == 0x80) {
				while (pieceLength > logPieceSize - 3 && ((unsigned char)stream->line[pieceLength - 1] & 0xC0) == 0x80) {
					pieceLength--;
				}
				if (((unsigned char)stream->line[pieceLength - 1] & 0xC0) == 0xC0) {
					pieceLength--;
				}
			}
			sendLogLine(stream, pieceLength);
		}
		stream->line[stream->length++] = (char)byte;
	}
}

// logsRedirected is set once fd 1 and fd 2 go to the pipes, and logsEnded
// once readLogStreams has read both to their close.
static int logsRedirected;
static int logsEnded;

// readLogStreams reads both streams until both close, sending a last line
// with no newline when its stream closes.
static void* readLogStreams(void* unused) {
	char bytes[4096];
	while (logPipes[0].fd >= 0 || logPipes[1].fd >= 0) {
		if (poll(logPipes, 2, -1) < 0) {
			if (errno == EINTR) {
				continue;
			}
			return NULL;
		}
		for (int i = 0; i < 2; i++) {
			if (logPipes[i].revents == 0) {
				continue;
			}
			ssize_t count = read(logPipes[i].fd, bytes, sizeof bytes);
			if (count > 0) {
				takeLogBytes(&logStreams[i], bytes, (size_t)count);
			} else if (count == 0 || errno != EINTR) {
				if (logStreams[i].length > 0) {
					sendLogLine(&logStreams[i], logStreams[i].length);
				}
				close(logPipes[i].fd);
				logPipes[i].fd = -1;
			}
		}
	}
	__atomic_store_n(&logsEnded, 1, __ATOMIC_RELEASE);
	return NULL;
}

// redirectStandardStreams points fd 1 and fd 2 at pipes the reading thread
// empties into logcat, and leaves both as they were when it cannot. Its
// priority runs it before Go's runtime starts, so before any Go code writes.
__attribute__((constructor(101))) static void redirectStandardStreams(void) {
	int ends[2][2] = {{-1, -1}, {-1, -1}};
	pthread_t thread;
	if (pipe(ends[0]) == 0 && pipe(ends[1]) == 0) {
		logPipes[0].fd = ends[0][0];
		logPipes[1].fd = ends[1][0];
		if (pthread_create(&thread, NULL, readLogStreams, NULL) == 0) {
			pthread_detach(thread);
			for (int i = 0; i < 2; i++) {
				dup2(ends[i][1], i + 1);
				close(ends[i][1]);
			}
			setvbuf(stdout, NULL, _IOLBF, 0);
			logsRedirected = 1;
			return;
		}
	}
	for (int i = 0; i < 4; i++) {
		if (ends[i / 2][i % 2] >= 0) {
			close(ends[i / 2][i % 2]);
		}
	}
}

// logEndTimeout is how long hostEndLogs waits for the thread, in
// milliseconds: what a process still running a child that holds fd 1 or 2
// waits before it ends.
#define logEndTimeout 1000

// hostEndLogs, as the process ends, points fd 1 and fd 2 at /dev/null,
// closing the pipes' writing ends, and waits until the thread has sent to
// logcat what it had not read, or logEndTimeout has passed. Where the
// streams were never redirected, it does nothing.
void hostEndLogs(void) {
	if (!logsRedirected) {
		return;
	}
	fflush(stdout);
	fflush(stderr);
	int nullDevice = open("/dev/null", O_WRONLY);
	if (nullDevice < 0) {
		return;
	}
	dup2(nullDevice, 1);
	dup2(nullDevice, 2);
	close(nullDevice);
	for (int waited = 0; waited < logEndTimeout && !__atomic_load_n(&logsEnded, __ATOMIC_ACQUIRE); waited++) {
		usleep(1000);
	}
}
