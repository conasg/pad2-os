#!/usr/bin/env python3
"""Owning-process binding to the native updater actions; no standalone CLI.

Enrollment and helper hashes must come from independently approved root-owned
configuration. This layer does not adopt process/device descriptors from IPC.
The coordinator still owns journal policy, worker checkpoints and recovery.
"""
import ctypes
import fcntl
import hashlib
import os
from pathlib import Path
import stat
import uuid


class NativeError(OSError):pass


def pin(path,digest):
    fd=os.open(path,os.O_RDONLY|os.O_NOFOLLOW|os.O_CLOEXEC)
    try:
        s=os.fstat(fd)
        if not stat.S_ISREG(s.st_mode) or s.st_uid!=0 or s.st_nlink!=1 or s.st_mode&0o022 or not 4<=s.st_size<=32*1024*1024:raise NativeError('Untrusted native helper: '+str(path))
        fcntl.flock(fd,fcntl.LOCK_SH|fcntl.LOCK_NB);h=hashlib.sha256()
        while data:=os.read(fd,65536):h.update(data)
        if h.hexdigest()!=digest:raise NativeError('Native helper hash differs')
        return fd
    except BaseException:os.close(fd);raise


class NativeOwner:
    ARM=ctypes.CFUNCTYPE(ctypes.c_int,ctypes.c_void_p)
    STATE=('role','original_failed','readonly','partition_claim','ready','valid','error_code','errno','cleanup_ready','enabled','claim_released','mount_phase','mount_descriptor','worker_reaped','restored_health','restored_mount','prepared','retired','initial_health','mount_intent')
    def __init__(self,library,library_sha,enrollment,helpers):
        self.creator=(os.getpid(),os.stat('/proc/thread-self/ns/mnt').st_ino);self.handle=None;self.library_fd=-1;self.callback_operation=None
        self.library_fd=pin(library,library_sha)
        try:
            self.lib=ctypes.CDLL('/proc/self/fd/'+str(self.library_fd),use_errno=True)
            C=ctypes;cptr=C.c_void_p;string=C.c_char_p
            self.lib.Pad2UpdateAbi.restype=C.c_uint32
            if self.lib.Pad2UpdateAbi()!=1:raise NativeError('Native updater ABI mismatch')
            self.lib.Pad2UpdateOpen.argtypes=[string,string,C.c_uint32,C.c_uint64,C.c_uint32,C.c_uint64,C.c_uint64,string,string]+[string]*10;self.lib.Pad2UpdateOpen.restype=cptr
            for name in ('Prepare','Mount','RunWorker','CleanupClaim','Restore'):
                f=getattr(self.lib,'Pad2Update'+name);f.argtypes=[cptr];f.restype=C.c_int
            for name in ('Enable','ReleaseClaim'):
                f=getattr(self.lib,'Pad2Update'+name);f.argtypes=[cptr,self.ARM,cptr];f.restype=C.c_int
            self.lib.Pad2UpdateCreateWorker.argtypes=[cptr,C.c_int,string,string,string,C.c_uint];self.lib.Pad2UpdateCreateWorker.restype=C.c_int
            for name in ('WorkerHandle','MountHandle'):
                f=getattr(self.lib,'Pad2Update'+name);f.argtypes=[cptr];f.restype=C.c_int
            self.lib.Pad2UpdateFinishWorker.argtypes=[cptr,C.c_int,C.POINTER(C.c_int)];self.lib.Pad2UpdateFinishWorker.restype=C.c_int
            self.lib.Pad2UpdateState.argtypes=[cptr,C.POINTER(C.c_int),C.POINTER(C.c_uint64)];self.lib.Pad2UpdateState.restype=C.c_int
            self.lib.Pad2UpdateError.argtypes=[cptr];self.lib.Pad2UpdateError.restype=string
            self.lib.Pad2UpdateClose.argtypes=[cptr,C.c_int];self.lib.Pad2UpdateClose.restype=C.c_int
            e=enrollment;h=helpers
            strings=[e['target'],h['guard'],h['guard_sha256'],h['checker'],h['checker_sha256'],h['interpreter'],h['interpreter_sha256'],h['worker'],h['worker_sha256'],h['library_directory']]
            self.handle=self.lib.Pad2UpdateOpen(e['partition'].encode(),e['parent'].encode(),e['block_bytes'],e['last_lba'],e['partition_number'],e['first_lba'],e['block_count'],uuid.UUID(e['disk_guid']).bytes_le,uuid.UUID(e['partition_guid']).bytes_le,*[str(v).encode() for v in strings])
            if not self.handle:raise NativeError('Native enrolled-owner construction refused')
        except BaseException:
            os.close(self.library_fd);self.library_fd=-1;raise
    def _check(self):
        if not self.handle or self.creator!=(os.getpid(),os.stat('/proc/thread-self/ns/mnt').st_ino):raise NativeError('Closed or inherited native owner')
    def _refused(self):
        self._check();raise NativeError(self.lib.Pad2UpdateError(self.handle).decode())
    def action(self,name):
        self._check()
        if getattr(self.lib,'Pad2Update'+name)(self.handle)!=1:self._refused()
    def armed_action(self,name,callback):
        self._check();errors=[]
        def arm(_):
            try:
                self.callback_operation=name;answer=callback()
                if answer is not None:raise NativeError('Intent callback must return None after durable success')
                return 1
            except BaseException as error:errors.append(error);return 0
            finally:self.callback_operation=None
        trampoline=self.ARM(arm)
        ok=getattr(self.lib,'Pad2Update'+name)(self.handle,trampoline,None)
        if errors:raise errors[0]
        if ok!=1:self._refused()
    def state(self):
        self._check();values=(ctypes.c_int*20)();ids=(ctypes.c_uint64*4)()
        if self.lib.Pad2UpdateState(self.handle,values,ids)!=1:self._refused()
        result=dict(zip(self.STATE,values));result.update(device=ids[0],disk_sequence=ids[1],namespace=ids[2],blocks=ids[3]);return result
    def create_worker(self,sock,mode,root,session,timeout=60):
        self._check()
        if self.lib.Pad2UpdateCreateWorker(self.handle,sock,mode.encode(),str(root).encode(),session.encode(),int(timeout*1000))!=1:self._refused()
    def worker_handle(self):
        self._check();fd=self.lib.Pad2UpdateWorkerHandle(self.handle)
        if fd<0:self._refused()
        return fd
    def mounted_root(self):
        self._check();fd=self.lib.Pad2UpdateMountHandle(self.handle)
        if fd<0:self._refused()
        return os.dup(fd)
    def finish_worker(self,terminate=False):
        self._check();values=(ctypes.c_int*9)()
        if self.lib.Pad2UpdateFinishWorker(self.handle,int(terminate),values)!=1:self._refused()
        return dict(zip(('init_status','report_valid','worker_valid','worker_status','reason','phase','requests','acknowledgements','system_error'),values))
    def close(self,abandon=False):
        self._check()
        if self.lib.Pad2UpdateClose(self.handle,int(abandon))!=1:self._refused()
        self.handle=None;os.close(self.library_fd);self.library_fd=-1


def emergency_protect(library,library_sha,enrollment):
    """Fresh enrolled observation/protection only; caller owns death/reap policy.

    Action 1: already RO, 2: claimed RO applied, 3: busy/deferred, 0: failure.
    No action means filesystem health, mount restoration or index retirement.
    """
    fd=pin(library,library_sha)
    try:
        C=ctypes;lib=C.CDLL('/proc/self/fd/'+str(fd));function=lib.Pad2UpdateEmergencyProtect
        function.argtypes=[C.c_char_p,C.c_char_p,C.c_uint32,C.c_uint64,C.c_uint32,C.c_uint64,C.c_uint64,C.c_char_p,C.c_char_p,C.POINTER(C.c_int)];function.restype=C.c_int
        e=enrollment;values=(C.c_int*7)()
        if function(e['partition'].encode(),e['parent'].encode(),e['block_bytes'],e['last_lba'],e['partition_number'],e['first_lba'],e['block_count'],uuid.UUID(e['disk_guid']).bytes_le,uuid.UUID(e['partition_guid']).bytes_le,values)!=1:raise NativeError('Emergency protection invocation refused')
        return dict(zip(('action','identity_verified','mutation_attempted','readonly_observed','claim_held','error_code','errno'),values))
    finally:os.close(fd)
