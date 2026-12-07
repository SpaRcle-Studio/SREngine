import json
import queue
import socket
import threading
import time


class AutomationError(Exception):
    def __init__(self, code, message):
        super().__init__(f"{message} (code {code})")
        self.code = code
        self.message = message


class Client:
    """One connection to the Automation server: JSON messages with a Content-Length header.
    Responses are matched by id, events (method "event") are queued and read with NextEvent/WaitEvent.
    Calls may come from several threads at once."""

    CLIENT_TIMEOUT_MARGIN = 10.0
    # Every engine command has its own deadline and answers by it; this only guards against a hung engine
    DEFAULT_TIMEOUT = 600.0

    def __init__(self, port, token, host="127.0.0.1", connectTimeout=10.0):
        self._socket = socket.create_connection((host, port), connectTimeout)
        self._socket.settimeout(None)
        self._sendLock = threading.Lock()
        self._pendingLock = threading.Lock()
        self._pending = {}
        self._nextId = 1
        self._events = queue.Queue()
        self._isClosed = False
        self._reader = threading.Thread(target=self._Read, name="srengine-automation", daemon=True)
        self._reader.start()
        try:
            self.hello = self.Call("rpc.hello", {"token": token})
        except Exception:
            self.Close()
            raise

    def Call(self, method, params=None, timeout=None):
        """Sends a request and waits for its response. Without timeout: the "timeout" parameter + 10 s, otherwise
        the engine's own deadline of the command. When the wait runs out the call is cancelled on the engine (rpc.cancel)"""
        if timeout is None:
            commandTimeout = (params or {}).get("timeout")
            timeout = (commandTimeout + self.CLIENT_TIMEOUT_MARGIN) if isinstance(commandTimeout, (int, float)) and commandTimeout > 0 else self.DEFAULT_TIMEOUT

        waiter = threading.Event()
        slot = {"event": waiter, "message": None}
        with self._pendingLock:
            if self._isClosed:
                raise AutomationError(-1, "connection is closed")
            requestId = self._nextId
            self._nextId += 1
            self._pending[requestId] = slot

        try:
            self._Send({"jsonrpc": "2.0", "id": requestId, "method": method, "params": params or {}})
        except OSError as error:
            with self._pendingLock:
                self._pending.pop(requestId, None)
            raise AutomationError(-1, f"connection lost while sending {method}: {error}")

        if not waiter.wait(timeout):
            with self._pendingLock:
                self._pending.pop(requestId, None)
            if method != "rpc.cancel":
                try:
                    self._Send({"jsonrpc": "2.0", "method": "rpc.cancel", "params": {"id": requestId}})
                except OSError:
                    pass
            raise AutomationError(-1, f"no response to {method} in {timeout:.0f} s")

        message = slot["message"]
        if message is None:
            raise AutomationError(-1, f"connection closed while waiting for {method}")

        if "error" in message:
            error = message["error"] or {}
            raise AutomationError(error.get("code", -1), error.get("message", "unknown error"))

        return message.get("result")

    def NextEvent(self, timeout=0.0):
        try:
            return self._events.get(timeout=timeout) if timeout > 0 else self._events.get_nowait()
        except queue.Empty:
            return None

    def WaitEvent(self, predicate, timeout=30.0):
        """First event for which predicate(params) is true; other events are dropped"""
        deadline = time.monotonic() + timeout
        while True:
            left = deadline - time.monotonic()
            if left <= 0:
                raise AutomationError(-1, f"no matching event in {timeout:.0f} s")
            event = self.NextEvent(left)
            if event is not None and predicate(event):
                return event

    def IsClosed(self):
        return self._isClosed

    def Close(self):
        try:
            self._socket.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self._socket.close()

    def _Send(self, message):
        body = json.dumps(message, ensure_ascii=False).encode("utf-8")
        packet = b"Content-Length: " + str(len(body)).encode("ascii") + b"\r\n\r\n" + body
        with self._sendLock:
            self._socket.sendall(packet)

    def _Read(self):
        buffer = b""
        try:
            while True:
                chunk = self._socket.recv(65536)
                if not chunk:
                    break
                buffer += chunk

                while True:
                    headerEnd = buffer.find(b"\r\n\r\n")
                    if headerEnd < 0:
                        break

                    length = None
                    for line in buffer[:headerEnd].split(b"\r\n"):
                        if line.lower().startswith(b"content-length:"):
                            length = int(line.split(b":", 1)[1].strip())
                    if length is None:
                        raise ValueError("message without Content-Length")

                    if len(buffer) < headerEnd + 4 + length:
                        break

                    body = buffer[headerEnd + 4:headerEnd + 4 + length]
                    buffer = buffer[headerEnd + 4 + length:]

                    # Engine strings (log lines, paths) may be in the system code page, not UTF-8
                    try:
                        message = json.loads(body.decode("utf-8", errors="replace"))
                    except ValueError:
                        continue
                    self._Dispatch(message)
        except (OSError, ValueError):
            pass
        finally:
            with self._pendingLock:
                self._isClosed = True
                pending = list(self._pending.values())
                self._pending.clear()
            for slot in pending:
                slot["event"].set()

    def _Dispatch(self, message):
        if message.get("method") == "event":
            self._events.put(message.get("params") or {})
            return

        with self._pendingLock:
            slot = self._pending.pop(message.get("id"), None)
        if slot is not None:
            slot["message"] = message
            slot["event"].set()
