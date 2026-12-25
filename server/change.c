/*
 * Server-side change notification management
 *
 * Copyright (C) 1998 Alexandre Julliard
 * Copyright (C) 2006 Mike McCormack
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "config.h"

#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <limits.h>
#include <dirent.h>
#include <errno.h>
#include <unistd.h>
#include <poll.h>
#ifdef HAVE_SYS_INOTIFY_H
#include <sys/inotify.h>
#elif defined(__APPLE__)
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/attr.h>
#include <sys/mount.h>
/* names that are also in the Windows headers */
#define GetCurrentProcess GetCurrentProcess_Mac
#define GetCurrentThread GetCurrentThread_Mac
#define GetProcessInformation GetProcessInformation_Mac
#define FindResource FindResource_Mac
#define LoadResource LoadResource_Mac
#include <CoreServices/CoreServices.h>
#undef GetCurrentProcess
#undef GetCurrentThread
#undef GetProcessInformation
#undef FindResource
#undef LoadResource
#endif

#include "ntstatus.h"
#include "windef.h"

#include "file.h"
#include "handle.h"
#include "thread.h"
#include "request.h"
#include "process.h"
#include "security.h"
#include "winternl.h"

/* dnotify support */

#ifdef linux
#ifndef F_NOTIFY
#define F_NOTIFY 1026
#define DN_ACCESS       0x00000001      /* File accessed */
#define DN_MODIFY       0x00000002      /* File modified */
#define DN_CREATE       0x00000004      /* File created */
#define DN_DELETE       0x00000008      /* File removed */
#define DN_RENAME       0x00000010      /* File renamed */
#define DN_ATTRIB       0x00000020      /* File changed attributes */
#define DN_MULTISHOT    0x80000000      /* Don't remove notifier */
#endif
#endif

/* inotify support */

struct inode;

static void free_inode( struct inode *inode );

static struct fd *inotify_fd;

struct change_record {
    struct list entry;
    unsigned int cookie;
    struct filesystem_event event;
};

struct dir
{
    struct object  obj;      /* object header */
    struct fd     *fd;       /* file descriptor to the directory */
    mode_t         mode;     /* file stat.st_mode */
    uid_t          uid;      /* file stat.st_uid */
    struct list    entry;    /* entry in global change notifications list */
    unsigned int   filter;   /* notification filter */
    volatile int   notified; /* SIGIO counter */
    int            want_data; /* return change data */
    int            subtree;  /* do we want to watch subdirectories? */
    struct list    change_records;   /* data for the change */
    struct list    in_entry; /* entry in the inode dirs list */
    struct inode  *inode;    /* inode of the associated directory */
    struct process *client_process;  /* client process that has a cache for this directory */
    int             client_entry;    /* entry in client process cache */
    struct list    kernel_object;    /* list of kernel object pointers */
};

static struct fd *dir_get_fd( struct object *obj );
static struct security_descriptor *dir_get_sd( struct object *obj );
static int dir_set_sd( struct object *obj, const struct security_descriptor *sd,
                       unsigned int set_info );
static void dir_dump( struct object *obj, int verbose );
static int dir_close_handle( struct object *obj, struct process *process, obj_handle_t handle );
static void dir_destroy( struct object *obj );
static struct list *dir_get_kernel_obj_list( struct object *obj );

static const struct object_ops dir_ops =
{
    .size                = sizeof(struct dir),
    .type                = &file_type,
    .dump                = dir_dump,
    .get_fd              = dir_get_fd,
    .get_sync            = default_fd_get_sync,
    .get_sd              = dir_get_sd,
    .set_sd              = dir_set_sd,
    .get_full_name       = default_fd_get_full_name,
    .get_kernel_obj_list = dir_get_kernel_obj_list,
    .close_handle        = dir_close_handle,
    .destroy             = dir_destroy,
};

static int dir_get_poll_events( struct fd *fd );
static enum server_fd_type dir_get_fd_type( struct fd *fd );

static const struct fd_ops dir_fd_ops =
{
    .get_poll_events = dir_get_poll_events,
    .get_fd_type     = dir_get_fd_type,
    .get_file_info   = default_fd_get_file_info,
    .set_file_info   = default_fd_set_file_info,
    .ioctl           = default_fd_ioctl,
    .queue_async     = default_fd_queue_async,
};

static struct list change_list = LIST_INIT(change_list);

/* per-process structure to keep track of cache entries on the client size */
struct dir_cache
{
    unsigned int  size;
    unsigned int  count;
    unsigned char state[1];
};

enum dir_cache_state
{
    DIR_CACHE_STATE_FREE,
    DIR_CACHE_STATE_INUSE,
    DIR_CACHE_STATE_RELEASED
};

/* return an array of cache entries that can be freed on the client side */
static int *get_free_dir_cache_entries( struct process *process, data_size_t *size )
{
    int *ret;
    struct dir_cache *cache = process->dir_cache;
    unsigned int i, j, count;

    if (!cache) return NULL;
    for (i = count = 0; i < cache->count && count < *size / sizeof(*ret); i++)
        if (cache->state[i] == DIR_CACHE_STATE_RELEASED) count++;
    if (!count) return NULL;

    if ((ret = malloc( count * sizeof(*ret) )))
    {
        for (i = j = 0; j < count; i++)
        {
            if (cache->state[i] != DIR_CACHE_STATE_RELEASED) continue;
            cache->state[i] = DIR_CACHE_STATE_FREE;
            ret[j++] = i;
        }
        *size = count * sizeof(*ret);
    }
    return ret;
}

/* allocate a new client-side directory cache entry */
static int alloc_dir_cache_entry( struct dir *dir, struct process *process )
{
    unsigned int i = 0;
    struct dir_cache *cache = process->dir_cache;

    if (cache)
        for (i = 0; i < cache->count; i++)
            if (cache->state[i] == DIR_CACHE_STATE_FREE) goto found;

    if (!cache || cache->count == cache->size)
    {
        unsigned int size = cache ? cache->size * 2 : 256;
        if (!(cache = realloc( cache, offsetof( struct dir_cache, state[size] ))))
        {
            set_error( STATUS_NO_MEMORY );
            return -1;
        }
        process->dir_cache = cache;
        cache->size = size;
    }
    cache->count = i + 1;

found:
    cache->state[i] = DIR_CACHE_STATE_INUSE;
    return i;
}

/* release a directory cache entry; it will be freed on the client side on the next cache request */
static void release_dir_cache_entry( struct dir *dir )
{
    struct dir_cache *cache;

    if (!dir->client_process) return;
    cache = dir->client_process->dir_cache;
    cache->state[dir->client_entry] = DIR_CACHE_STATE_RELEASED;
    release_object( dir->client_process );
    dir->client_process = NULL;
}

static void dnotify_adjust_changes( struct dir *dir )
{
#if defined(F_SETSIG) && defined(F_NOTIFY)
    int fd = get_unix_fd( dir->fd );
    unsigned int filter = dir->filter;
    unsigned int val;
    if ( 0 > fcntl( fd, F_SETSIG, SIGIO) )
        return;

    val = DN_MULTISHOT;
    if (filter & FILE_NOTIFY_CHANGE_FILE_NAME)
        val |= DN_RENAME | DN_DELETE | DN_CREATE;
    if (filter & FILE_NOTIFY_CHANGE_DIR_NAME)
        val |= DN_RENAME | DN_DELETE | DN_CREATE;
    if (filter & FILE_NOTIFY_CHANGE_ATTRIBUTES)
        val |= DN_ATTRIB;
    if (filter & FILE_NOTIFY_CHANGE_SIZE)
        val |= DN_MODIFY;
    if (filter & FILE_NOTIFY_CHANGE_LAST_WRITE)
        val |= DN_MODIFY;
    if (filter & FILE_NOTIFY_CHANGE_LAST_ACCESS)
        val |= DN_ACCESS;
    if (filter & FILE_NOTIFY_CHANGE_CREATION)
        val |= DN_CREATE;
    if (filter & FILE_NOTIFY_CHANGE_SECURITY)
        val |= DN_ATTRIB;
    fcntl( fd, F_NOTIFY, val );
#endif
}

/* insert change in the global list */
static inline void insert_change( struct dir *dir )
{
    sigset_t sigset;

    sigemptyset( &sigset );
    sigaddset( &sigset, SIGIO );
    sigprocmask( SIG_BLOCK, &sigset, NULL );
    list_add_head( &change_list, &dir->entry );
    sigprocmask( SIG_UNBLOCK, &sigset, NULL );
}

/* remove change from the global list */
static inline void remove_change( struct dir *dir )
{
    sigset_t sigset;

    sigemptyset( &sigset );
    sigaddset( &sigset, SIGIO );
    sigprocmask( SIG_BLOCK, &sigset, NULL );
    list_remove( &dir->entry );
    sigprocmask( SIG_UNBLOCK, &sigset, NULL );
}

static void dir_dump( struct object *obj, int verbose )
{
    struct dir *dir = (struct dir *)obj;
    assert( obj->ops == &dir_ops );
    fprintf( stderr, "Dirfile fd=%p filter=%08x\n", dir->fd, dir->filter );
}

/* enter here directly from SIGIO signal handler */
void do_change_notify( int unix_fd )
{
    struct dir *dir;

    /* FIXME: this is O(n) ... probably can be improved */
    LIST_FOR_EACH_ENTRY( dir, &change_list, struct dir, entry )
    {
        if (get_unix_fd( dir->fd ) != unix_fd) continue;
        dir->notified = 1;
        break;
    }
}

/* SIGIO callback, called synchronously with the poll loop */
void sigio_callback(void)
{
    struct dir *dir;

    LIST_FOR_EACH_ENTRY( dir, &change_list, struct dir, entry )
    {
        if (!dir->notified) continue;
        dir->notified = 0;
        fd_async_wake_up( dir->fd, ASYNC_TYPE_WAIT, STATUS_ALERTED );
    }
}

static struct fd *dir_get_fd( struct object *obj )
{
    struct dir *dir = (struct dir *)obj;
    assert( obj->ops == &dir_ops );
    return (struct fd *)grab_object( dir->fd );
}

static int get_dir_unix_fd( struct dir *dir )
{
    return get_unix_fd( dir->fd );
}

static struct security_descriptor *dir_get_sd( struct object *obj )
{
    struct dir *dir = (struct dir *)obj;
    int unix_fd;
    struct stat st;
    struct security_descriptor *sd;
    assert( obj->ops == &dir_ops );

    unix_fd = get_dir_unix_fd( dir );

    if (unix_fd == -1 || fstat( unix_fd, &st ) == -1)
        return obj->sd;

    /* mode and uid the same? if so, no need to re-generate security descriptor */
    if (obj->sd &&
        (st.st_mode & (S_IRWXU|S_IRWXO)) == (dir->mode & (S_IRWXU|S_IRWXO)) &&
        (st.st_uid == dir->uid))
        return obj->sd;

    sd = mode_to_sd( st.st_mode,
                     security_unix_uid_to_sid( st.st_uid ),
                     token_get_primary_group( current->process->token ));
    if (!sd) return obj->sd;

    dir->mode = st.st_mode;
    dir->uid = st.st_uid;
    free( obj->sd );
    obj->sd = sd;
    return sd;
}

static int dir_set_sd( struct object *obj, const struct security_descriptor *sd,
                       unsigned int set_info )
{
    struct dir *dir = (struct dir *)obj;
    const struct sid *owner;
    struct stat st;
    mode_t mode;
    int unix_fd;

    assert( obj->ops == &dir_ops );

    unix_fd = get_dir_unix_fd( dir );

    if (unix_fd == -1 || fstat( unix_fd, &st ) == -1) return 1;

    if (set_info & OWNER_SECURITY_INFORMATION)
    {
        owner = sd_get_owner( sd );
        if (!owner)
        {
            set_error( STATUS_INVALID_SECURITY_DESCR );
            return 0;
        }
        if (!obj->sd || !equal_sid( owner, sd_get_owner( obj->sd ) ))
        {
            /* FIXME: get Unix uid and call fchown */
        }
    }
    else if (obj->sd)
        owner = sd_get_owner( obj->sd );
    else
        owner = token_get_owner( current->process->token );

    if (set_info & DACL_SECURITY_INFORMATION)
    {
        /* keep the bits that we don't map to access rights in the ACL */
        mode = st.st_mode & (S_ISUID|S_ISGID|S_ISVTX);
        mode |= sd_to_mode( sd, owner );

        if (((st.st_mode ^ mode) & (S_IRWXU|S_IRWXG|S_IRWXO)) && fchmod( unix_fd, mode ) == -1)
        {
            file_set_error();
            return 0;
        }
    }
    return 1;
}

static struct change_record *get_first_change_record( struct dir *dir )
{
    struct list *ptr = list_head( &dir->change_records );
    if (!ptr) return NULL;
    list_remove( ptr );
    return LIST_ENTRY( ptr, struct change_record, entry );
}

static int dir_close_handle( struct object *obj, struct process *process, obj_handle_t handle )
{
    struct dir *dir = (struct dir *)obj;

    if (obj->handle_count == 1) release_dir_cache_entry( dir ); /* closing last handle, release cache */
    return 1;  /* ok to close */
}

static void dir_destroy( struct object *obj )
{
    struct change_record *record;
    struct dir *dir = (struct dir *)obj;
    assert (obj->ops == &dir_ops);

    if (dir->filter)
        remove_change( dir );

    if (dir->inode)
    {
        list_remove( &dir->in_entry );
        free_inode( dir->inode );
    }

    while ((record = get_first_change_record( dir ))) free( record );

    release_dir_cache_entry( dir );
    release_object( dir->fd );

    if (inotify_fd && list_empty( &change_list ))
    {
        release_object( inotify_fd );
        inotify_fd = NULL;
    }
}

static struct list *dir_get_kernel_obj_list( struct object *obj )
{
    struct dir *dir = (struct dir *)obj;
    return &dir->kernel_object;
}

struct dir *get_dir_obj( struct process *process, obj_handle_t handle, unsigned int access )
{
    return (struct dir *)get_handle_obj( process, handle, access, &dir_ops );
}

static int dir_get_poll_events( struct fd *fd )
{
    return 0;
}

static enum server_fd_type dir_get_fd_type( struct fd *fd )
{
    return FD_TYPE_DIR;
}

#ifdef HAVE_SYS_INOTIFY_H

#define HASH_SIZE 31

struct inode {
    struct list ch_entry;    /* entry in the children list */
    struct list children;    /* children of this inode */
    struct inode *parent;    /* parent of this inode */
    struct list dirs;        /* directory handles watching this inode */
    struct list ino_entry;   /* entry in the inode hash */
    struct list wd_entry;    /* entry in the watch descriptor hash */
    dev_t dev;               /* device number */
    ino_t ino;               /* device's inode number */
    int wd;                  /* inotify's watch descriptor */
    char *name;              /* basename name of the inode */
};

static struct list inode_hash[ HASH_SIZE ];
static struct list wd_hash[ HASH_SIZE ];

static int inotify_add_dir( char *path, unsigned int filter );

static struct inode *inode_from_wd( int wd )
{
    struct list *bucket = &wd_hash[ wd % HASH_SIZE ];
    struct inode *inode;

    LIST_FOR_EACH_ENTRY( inode, bucket, struct inode, wd_entry )
        if (inode->wd == wd)
            return inode;

    return NULL;
}

static inline struct list *get_hash_list( dev_t dev, ino_t ino )
{
    return &inode_hash[ (ino ^ dev) % HASH_SIZE ];
}

static struct inode *find_inode( dev_t dev, ino_t ino )
{
    struct list *bucket = get_hash_list( dev, ino );
    struct inode *inode;

    LIST_FOR_EACH_ENTRY( inode, bucket, struct inode, ino_entry )
        if (inode->ino == ino && inode->dev == dev)
             return inode;

    return NULL;
}

static struct inode *create_inode( dev_t dev, ino_t ino )
{
    struct inode *inode;

    inode = malloc( sizeof *inode );
    if (inode)
    {
        list_init( &inode->children );
        list_init( &inode->dirs );
        inode->ino = ino;
        inode->dev = dev;
        inode->wd = -1;
        inode->parent = NULL;
        inode->name = NULL;
        list_add_tail( get_hash_list( dev, ino ), &inode->ino_entry );
    }
    return inode;
}

static struct inode *get_inode( dev_t dev, ino_t ino )
{
    struct inode *inode;

    inode = find_inode( dev, ino );
    if (inode)
        return inode;
    return create_inode( dev, ino );
}

static void inode_set_wd( struct inode *inode, int wd )
{
    if (inode->wd != -1)
        list_remove( &inode->wd_entry );
    inode->wd = wd;
    list_add_tail( &wd_hash[ wd % HASH_SIZE ], &inode->wd_entry );
}

static void inode_set_name( struct inode *inode, const char *name )
{
    free (inode->name);
    inode->name = name ? strdup( name ) : NULL;
}

static void free_inode( struct inode *inode )
{
    int subtree = 0, watches = 0;
    struct inode *tmp, *next;
    struct dir *dir;

    LIST_FOR_EACH_ENTRY( dir, &inode->dirs, struct dir, in_entry )
    {
        subtree |= dir->subtree;
        watches++;
    }

    if (!subtree && !inode->parent)
    {
        LIST_FOR_EACH_ENTRY_SAFE( tmp, next, &inode->children,
                                  struct inode, ch_entry )
        {
            assert( tmp != inode );
            assert( tmp->parent == inode );
            free_inode( tmp );
        }
    }

    if (watches)
        return;

    if (inode->parent)
        list_remove( &inode->ch_entry );

    /* disconnect remaining children from the parent */
    LIST_FOR_EACH_ENTRY_SAFE( tmp, next, &inode->children, struct inode, ch_entry )
    {
        list_remove( &tmp->ch_entry );
        tmp->parent = NULL;
    }

    if (inode->wd != -1)
    {
        inotify_rm_watch( get_unix_fd( inotify_fd ), inode->wd );
        list_remove( &inode->wd_entry );
    }
    list_remove( &inode->ino_entry );

    free( inode->name );
    free( inode );
}

static struct inode *inode_add( struct inode *parent,
                                dev_t dev, ino_t ino, const char *name )
{
    struct inode *inode;
 
    inode = get_inode( dev, ino );
    if (!inode)
        return NULL;
 
    if (!inode->parent)
    {
        list_add_tail( &parent->children, &inode->ch_entry );
        inode->parent = parent;
        assert( inode != parent );
    }
    inode_set_name( inode, name );

    return inode;
}

static struct inode *inode_from_name( struct inode *inode, const char *name )
{
    struct inode *i;

    LIST_FOR_EACH_ENTRY( i, &inode->children, struct inode, ch_entry )
        if (i->name && !strcmp( i->name, name ))
            return i;
    return NULL;
}

static int inotify_get_poll_events( struct fd *fd );
static void inotify_poll_event( struct fd *fd, int event );

static const struct fd_ops inotify_fd_ops =
{
    .get_poll_events = inotify_get_poll_events,
    .poll_event      = inotify_poll_event,
};

static int inotify_get_poll_events( struct fd *fd )
{
    return POLLIN;
}

static void inotify_do_change_notify( struct dir *dir, unsigned int action,
                                      unsigned int cookie, const char *relpath )
{
    struct change_record *record;

    assert( dir->obj.ops == &dir_ops );

    if (dir->want_data)
    {
        size_t len = strlen(relpath);
        record = malloc( offsetof(struct change_record, event.name[len]) );
        if (!record)
            return;

        record->cookie = cookie;
        record->event.action = action;
        memcpy( record->event.name, relpath, len );
        record->event.len = len;

        list_add_tail( &dir->change_records, &record->entry );
    }

    fd_async_wake_up( dir->fd, ASYNC_TYPE_WAIT, STATUS_ALERTED );
}

static unsigned int filter_from_event( struct inotify_event *ie )
{
    unsigned int filter = 0;

    if (ie->mask & (IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE | IN_CREATE))
        filter |= FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME;
    if (ie->mask & IN_MODIFY)
        filter |= FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_LAST_ACCESS;
    if (ie->mask & IN_ATTRIB)
        filter |= FILE_NOTIFY_CHANGE_ATTRIBUTES | FILE_NOTIFY_CHANGE_SECURITY;
    if (ie->mask & IN_CREATE)
        filter |= FILE_NOTIFY_CHANGE_CREATION;

    if (ie->mask & IN_ISDIR)
        filter &= ~FILE_NOTIFY_CHANGE_FILE_NAME;
    else
        filter &= ~FILE_NOTIFY_CHANGE_DIR_NAME;

    return filter;
}

/* scan up the parent directories for watches */
static unsigned int filter_from_inode( struct inode *inode, int is_parent )
{
    unsigned int filter = 0;
    struct dir *dir;

    /* combine filters from parents watching subtrees */
    while (inode)
    {
        LIST_FOR_EACH_ENTRY( dir, &inode->dirs, struct dir, in_entry )
            if (dir->subtree || !is_parent)
                filter |= dir->filter;
        is_parent = 1;
        inode = inode->parent;
    }

    return filter;
}

static char *get_path_from_fd( int fd, int sz )
{
#ifdef linux
    char *ret = malloc( 32 + sz );

    if (ret) snprintf( ret, 32 + sz, "/proc/self/fd/%u", fd );
    return ret;
#elif defined(F_GETPATH)
    char *ret = malloc( PATH_MAX + sz );

    if (!ret) return NULL;
    if (!fcntl( fd, F_GETPATH, ret )) return ret;
    free( ret );
    return NULL;
#else
    return NULL;
#endif
}

static char *inode_get_path( struct inode *inode, int sz )
{
    struct list *head;
    char *path;
    int len;

    if (!inode)
        return NULL;

    head = list_head( &inode->dirs );
    if (head)
    {
        int unix_fd = get_unix_fd( LIST_ENTRY( head, struct dir, in_entry )->fd );
        if (!(path = get_path_from_fd( unix_fd, sz + 1 ))) return NULL;
        strcat( path, "/" );
        return path;
    }

    if (!inode->name)
        return NULL;

    len = strlen( inode->name );
    path = inode_get_path( inode->parent, sz + len + 1 );
    if (!path)
        return NULL;

    strcat( path, inode->name );
    strcat( path, "/" );

    return path;
}

static void inode_check_dir( struct inode *parent, const char *name )
{
    char *path;
    unsigned int filter;
    struct inode *inode;
    struct stat st;
    int wd = -1;

    path = inode_get_path( parent, strlen(name) );
    if (!path)
        return;

    strcat( path, name );

    if (stat( path, &st ) < 0)
        goto end;

    filter = filter_from_inode( parent, 1 );
    if (!filter)
        goto end;

    inode = inode_add( parent, st.st_dev, st.st_ino, name );
    if (!inode || inode->wd != -1)
        goto end;

    wd = inotify_add_dir( path, filter );
    if (wd != -1)
        inode_set_wd( inode, wd );
    else
        free_inode( inode );

end:
    free( path );
}

static int prepend( char **path, const char *segment )
{
    int extra;
    char *p;

    extra = strlen( segment ) + 1;
    if (*path)
    {
        int len = strlen( *path ) + 1;
        p = realloc( *path, len + extra );
        if (!p) return 0;
        memmove( &p[ extra ], p, len );
        p[ extra - 1 ] = '/';
        memcpy( p, segment, extra - 1 );
    }
    else
    {
        p = malloc( extra );
        if (!p) return 0;
        memcpy( p, segment, extra );
    }

    *path = p;

    return 1;
}

static void inotify_notify_all( struct inotify_event *ie )
{
    unsigned int filter, action;
    struct inode *inode, *i;
    char *path = NULL;
    struct dir *dir;

    inode = inode_from_wd( ie->wd );
    if (!inode)
    {
        fprintf( stderr, "no inode matches %d\n", ie->wd);
        return;
    }

    filter = filter_from_event( ie );
    
    if (ie->mask & IN_CREATE)
    {
        if (ie->mask & IN_ISDIR)
            inode_check_dir( inode, ie->name );

        action = FILE_ACTION_ADDED;
    }
    else if (ie->mask & IN_DELETE)
        action = FILE_ACTION_REMOVED;
    else if (ie->mask & IN_MOVED_FROM)
        action = FILE_ACTION_RENAMED_OLD_NAME;
    else if (ie->mask & IN_MOVED_TO)
        action = FILE_ACTION_RENAMED_NEW_NAME;
    else
        action = FILE_ACTION_MODIFIED;

    /*
     * Work our way up the inode hierarchy
     *  extending the relative path as we go
     *  and notifying all recursive watches.
     */
    if (!prepend( &path, ie->name ))
        return;

    for (i = inode; i; i = i->parent)
    {
        LIST_FOR_EACH_ENTRY( dir, &i->dirs, struct dir, in_entry )
            if ((filter & dir->filter) && (i==inode || dir->subtree))
                inotify_do_change_notify( dir, action, ie->cookie, path );

        if (!i->name || !prepend( &path, i->name ))
            break;
    }

    free( path );

    if (ie->mask & IN_DELETE)
    {
        i = inode_from_name( inode, ie->name );
        if (i)
            free_inode( i );
    }
}

static void inotify_poll_event( struct fd *fd, int event )
{
    int r, ofs, unix_fd;
    char buffer[0x1000];
    struct inotify_event *ie;

    unix_fd = get_unix_fd( fd );
    r = read( unix_fd, buffer, sizeof buffer );
    if (r < 0)
    {
        fprintf(stderr,"inotify_poll_event(): inotify read failed!\n");
        return;
    }

    for( ofs = 0; ofs < r - offsetof(struct inotify_event, name); )
    {
        ie = (struct inotify_event*) &buffer[ofs];
        ofs += offsetof( struct inotify_event, name[ie->len] );
        if (ofs > r) break;
        if (ie->len) inotify_notify_all( ie );
    }
}

static inline struct fd *create_inotify_fd( void )
{
    int unix_fd;

    unix_fd = inotify_init();
    if (unix_fd<0)
        return NULL;
    return create_anonymous_fd( &inotify_fd_ops, unix_fd, NULL, 0 );
}

static int map_flags( unsigned int filter )
{
    unsigned int mask;

    /* always watch these so we can track subdirectories in recursive watches */
    mask = (IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE | IN_CREATE | IN_DELETE_SELF);

    if (filter & FILE_NOTIFY_CHANGE_ATTRIBUTES)
        mask |= IN_ATTRIB;
    if (filter & FILE_NOTIFY_CHANGE_SIZE)
        mask |= IN_MODIFY;
    if (filter & FILE_NOTIFY_CHANGE_LAST_WRITE)
        mask |= IN_MODIFY;
    if (filter & FILE_NOTIFY_CHANGE_LAST_ACCESS)
        mask |= IN_MODIFY;
    if (filter & FILE_NOTIFY_CHANGE_SECURITY)
        mask |= IN_ATTRIB;

    return mask;
}

static int inotify_add_dir( char *path, unsigned int filter )
{
    int wd = inotify_add_watch( get_unix_fd( inotify_fd ),
                                path, map_flags( filter ) );
    if (wd != -1)
        set_fd_events( inotify_fd, POLLIN );
    return wd;
}

static int init_inotify( void )
{
    int i;

    if (inotify_fd)
        return 1;

    inotify_fd = create_inotify_fd();
    if (!inotify_fd)
        return 0;

    for (i=0; i<HASH_SIZE; i++)
    {
        list_init( &inode_hash[i] );
        list_init( &wd_hash[i] );
    }

    return 1;
}

static int inotify_adjust_changes( struct dir *dir )
{
    unsigned int filter;
    struct inode *inode;
    struct stat st;
    char *path;
    int wd, unix_fd;

    if (!inotify_fd)
        return 0;

    unix_fd = get_unix_fd( dir->fd );

    inode = dir->inode;
    if (!inode)
    {
        /* check if this fd is already being watched */
        if (-1 == fstat( unix_fd, &st ))
            return 0;

        inode = get_inode( st.st_dev, st.st_ino );
        if (!inode)
            inode = create_inode( st.st_dev, st.st_ino );
        if (!inode)
            return 0;
        list_add_tail( &inode->dirs, &dir->in_entry );
        dir->inode = inode;
    }

    filter = filter_from_inode( inode, 0 );

    if (!(path = get_path_from_fd( unix_fd, 0 ))) return 0;
    wd = inotify_add_dir( path, filter );
    free( path );
    if (wd == -1) return 0;

    inode_set_wd( inode, wd );

    return 1;
}

static char *get_basename( const char *link )
{
    char *buffer, *name = NULL;
    int r, n = 0x100;

    while (1)
    {
        buffer = malloc( n );
        if (!buffer) return NULL;

        r = readlink( link, buffer, n );
        if (r < 0)
            break;

        if (r < n)
        {
            name = buffer;
            break;
        }
        free( buffer );
        n *= 2;
    }

    if (name)
    {
        while (r > 0 && name[ r - 1 ] == '/' )
            r--;
        name[ r ] = 0;

        name = strrchr( name, '/' );
        if (name)
            name = strdup( &name[1] );
    }

    free( buffer );
    return name;
}

static void dir_add_to_existing_notify( struct dir *dir )
{
    struct inode *inode, *parent;
    unsigned int filter = 0;
    struct stat st, st_new;
    char *link, *name;
    int res, wd, unix_fd;

    if (!inotify_fd)
        return;

    unix_fd = get_unix_fd( dir->fd );

    /* check if it's in the list of inodes we want to watch */
    if (fstat( unix_fd, &st_new )) return;
    if (find_inode( st_new.st_dev, st_new.st_ino )) return;

    /* lookup the parent */
    if (!(link = get_path_from_fd( unix_fd, 3 ))) return;
    strcat( link, "/.." );
    res = stat( link, &st );
    free( link );
    if (res == -1) return;

    /*
     * If there's no parent, stop.  We could keep going adding
     *  ../ to the path until we hit the root of the tree or
     *  find a recursively watched ancestor.
     * Assume it's too expensive to search up the tree for now.
     */
    if (!(parent = find_inode( st.st_dev, st.st_ino ))) return;
    if (parent->wd == -1) return;

    if (!(filter = filter_from_inode( parent, 1 ))) return;
    if (!(link = get_path_from_fd( unix_fd, 0 ))) return;
    if (!(name = get_basename( link )))
    {
        free( link );
        return;
    }
    inode = inode_add( parent, st_new.st_dev, st_new.st_ino, name );
    if (inode)
    {
        /* Couldn't find this inode at the start of the function, must be new */
        assert( inode->wd == -1 );

        wd = inotify_add_dir( link, filter );
        if (wd != -1)
            inode_set_wd( inode, wd );
    }
    free( name );
    free( link );
}

#elif defined(__APPLE__)

/* Two sources on macOS:
 * - kqueue reports at once that names were added to or removed from a directory, but not which ones;
 * - FSEvents reports the paths of all changes, also below subdirectories, but later, and its flags add up over
 *   several changes of a file.
 * The names in a watched directory are remembered and compared, which gives the changes for the first one and
 * tells what is new in the second one. */

#define KNOWN_HASH_SIZE  257
#define MAX_NAMES        1000   /* read directories with more names only through FSEvents */
#define MAX_KNOWN        10000  /* files to remember in one watched directory */

struct known_file
{
    struct list     entry;       /* entry in the hash table of the inode */
    struct list     scan_entry;  /* entry in the list of new files of a scan */
    ino_t           dir_ino;     /* inode number in the directory entry, or 0 */
    ino_t           ino;         /* inode number of the file, another one for a mount point */
    mode_t          mode;
    uid_t           uid;
    off_t           size;
    struct timespec birthtime;
    struct timespec mtime;
    struct timespec ctime;
    unsigned int    stat_valid : 1;  /* are the fields other than the type known? */
    unsigned int    seen : 1;        /* found by the current scan */
    char            name[1];         /* path relative to the watched directory */
};

struct inode
{
    struct list      entry;      /* entry in inode list */
    struct list      dirs;       /* directory handles watching this inode */
    dev_t            dev;        /* device number */
    ino_t            ino;        /* device's inode number */
    struct fd       *fd;         /* file descriptor for kqueue events */
    char            *path;       /* current path of the directory */
    size_t           path_len;   /* length of the path without trailing slash */
    FSEventStreamRef stream;     /* stream of FSEvents events */
    int              use_names;  /* are names reported from kqueue events? */
    int              all_known;  /* are all names in the directory itself known? */
    int              has_ids;    /* do files keep their inode number on this volume? */
    unsigned int     nb_known;   /* number of known files */
    struct list      known[KNOWN_HASH_SIZE];
    ino_t            removed[64];  /* last files reported as removed, events for them can come later */
    unsigned int     removed_pos;
    struct timespec  start;      /* time when the watch was started */
};

struct fs_event
{
    struct list    entry;
    struct inode  *inode;
    unsigned int   flags;
    ino_t          ino;
    char           path[1];
};

static struct list inode_list = LIST_INIT( inode_list );

/* events are passed from the dispatch queue to the main loop */
static pthread_mutex_t fs_event_mutex = PTHREAD_MUTEX_INITIALIZER;
static struct list fs_event_list = LIST_INIT( fs_event_list );
static int fs_event_pipe[2] = { -1, -1 };
static dispatch_queue_t fs_event_queue;

/* The server forks without exec. CoreFoundation doesn't support that once it's initialized, so it is only
 * loaded when the first directory is watched. */
#define FSEVENTS_FUNCS \
    DO_FUNC(CFArrayCreate) \
    DO_FUNC(CFArrayGetValueAtIndex) \
    DO_FUNC(CFDictionaryGetValue) \
    DO_FUNC(CFNumberGetValue) \
    DO_FUNC(CFRelease) \
    DO_FUNC(CFStringCreateWithFileSystemRepresentation) \
    DO_FUNC(CFStringGetFileSystemRepresentation) \
    DO_FUNC(FSEventStreamCreate) \
    DO_FUNC(FSEventStreamInvalidate) \
    DO_FUNC(FSEventStreamRelease) \
    DO_FUNC(FSEventStreamSetDispatchQueue) \
    DO_FUNC(FSEventStreamStart) \
    DO_FUNC(FSEventStreamStop)

#define DO_FUNC(f) static typeof(f) *p##f;
FSEVENTS_FUNCS
#undef DO_FUNC
static const CFArrayCallBacks *pkCFTypeArrayCallBacks;
static CFStringRef fs_event_path_key, fs_event_id_key;

static int load_fsevents(void)
{
    static int loaded;
    void *handle;

    if (loaded) return loaded > 0;
    loaded = -1;
    if (!(handle = dlopen( "/System/Library/Frameworks/CoreServices.framework/CoreServices", RTLD_LAZY )))
        return 0;
#define DO_FUNC(f) if (!(p##f = dlsym( handle, #f ))) return 0;
    FSEVENTS_FUNCS
#undef DO_FUNC
    if (!(pkCFTypeArrayCallBacks = dlsym( handle, "kCFTypeArrayCallBacks" ))) return 0;
    /* kFSEventStreamEventExtendedDataPathKey and kFSEventStreamEventExtendedFileIDKey */
    if (!(fs_event_path_key = pCFStringCreateWithFileSystemRepresentation( NULL, "path" ))) return 0;
    if (!(fs_event_id_key = pCFStringCreateWithFileSystemRepresentation( NULL, "fileID" ))) return 0;
    loaded = 1;
    return 1;
}

static struct list *get_known_list( struct inode *inode, const char *name )
{
    unsigned int hash = 5381;

    while (*name) hash = hash * 33 + (unsigned char)*name++;
    return &inode->known[hash % KNOWN_HASH_SIZE];
}

static struct known_file *find_known_file( struct inode *inode, const char *name )
{
    struct known_file *file;

    LIST_FOR_EACH_ENTRY( file, get_known_list( inode, name ), struct known_file, entry )
        if (!strcmp( file->name, name )) return file;
    return NULL;
}

static void remove_known_file( struct inode *inode, struct known_file *file )
{
    list_remove( &file->entry );
    free( file );
    inode->nb_known--;
}

/* forget the known files, except for a complete list of names */
static void trim_known_files( struct inode *inode, int keep_names )
{
    struct known_file *file, *next;
    unsigned int i;

    for (i = 0; i < KNOWN_HASH_SIZE; i++)
        LIST_FOR_EACH_ENTRY_SAFE( file, next, &inode->known[i], struct known_file, entry )
            if (!keep_names || strchr( file->name, '/' )) remove_known_file( inode, file );
}

static struct known_file *add_known_file( struct inode *inode, const char *name, ino_t dir_ino, mode_t mode )
{
    size_t len = strlen( name );
    struct known_file *file;

    if (inode->nb_known >= MAX_KNOWN) trim_known_files( inode, inode->all_known );

    if (!(file = malloc( offsetof( struct known_file, name[len + 1] )))) return NULL;
    file->dir_ino = dir_ino;
    file->ino = 0;
    file->mode = mode;
    file->stat_valid = 0;
    file->seen = 1;
    list_init( &file->scan_entry );
    memcpy( file->name, name, len + 1 );
    list_add_head( get_known_list( inode, name ), &file->entry );
    inode->nb_known++;
    return file;
}

/* store the new state of a file, and return the filters that match the difference */
static unsigned int update_known_file( struct known_file *file, const struct stat *st )
{
    unsigned int filter = 0;

    if (file->stat_valid)
    {
        if (file->size != st->st_size) filter |= FILE_NOTIFY_CHANGE_SIZE;
        if (memcmp( &file->mtime, &st->st_mtimespec, sizeof(file->mtime) )) filter |= FILE_NOTIFY_CHANGE_LAST_WRITE;
        if (file->mode != st->st_mode || file->uid != st->st_uid)
            filter |= FILE_NOTIFY_CHANGE_ATTRIBUTES | FILE_NOTIFY_CHANGE_SECURITY;
        /* DOS attributes are stored in an extended attribute */
        if (!filter && memcmp( &file->ctime, &st->st_ctimespec, sizeof(file->ctime) ))
            filter |= FILE_NOTIFY_CHANGE_ATTRIBUTES;
    }
    file->stat_valid = 1;
    file->ino   = st->st_ino;
    file->mode  = st->st_mode;
    file->uid   = st->st_uid;
    file->size  = st->st_size;
    file->birthtime = st->st_birthtimespec;
    file->mtime = st->st_mtimespec;
    file->ctime = st->st_ctimespec;
    return filter;
}

/* check if there is another file with the same name now */
static int is_replaced( struct inode *inode, const struct known_file *file, const struct stat *st )
{
    if (file->stat_valid)
    {
        if (inode->has_ids) return file->ino != st->st_ino;
        return (file->mode & S_IFMT) != (st->st_mode & S_IFMT) ||
               memcmp( &file->birthtime, &st->st_birthtimespec, sizeof(file->birthtime) );
    }
    return inode->has_ids && file->dir_ino && file->dir_ino != st->st_ino && !S_ISDIR( st->st_mode );
}

static void add_removed( struct inode *inode, ino_t ino )
{
    if (!inode->has_ids) return;
    inode->removed[inode->removed_pos++ % ARRAY_SIZE(inode->removed)] = ino;
}

static int was_removed( struct inode *inode, ino_t ino )
{
    unsigned int i;

    if (!ino) return 0;
    for (i = 0; i < ARRAY_SIZE(inode->removed); i++) if (inode->removed[i] == ino) return 1;
    return 0;
}

static unsigned int get_name_filter( mode_t mode )
{
    return S_ISDIR( mode ) ? FILE_NOTIFY_CHANGE_DIR_NAME : FILE_NOTIFY_CHANGE_FILE_NAME;
}

static void notify_change( struct inode *inode, unsigned int action, unsigned int filter, unsigned int cookie,
                           const char *name )
{
    struct change_record *record;
    size_t len = strlen( name );
    struct dir *dir;

    LIST_FOR_EACH_ENTRY( dir, &inode->dirs, struct dir, in_entry )
    {
        if (!(dir->filter & filter)) continue;
        if (!dir->subtree && strchr( name, '/' )) continue;

        if (dir->want_data)
        {
            if (!(record = malloc( offsetof( struct change_record, event.name[len] )))) continue;
            record->cookie = cookie;
            record->event.action = action;
            record->event.len = len;
            memcpy( record->event.name, name, len );
            list_add_tail( &dir->change_records, &record->entry );
        }
        fd_async_wake_up( dir->fd, ASYNC_TYPE_WAIT, STATUS_ALERTED );
    }
}

static void notify_rename( struct inode *inode, unsigned int filter, const char *old_name, const char *new_name )
{
    static unsigned int cookie;

    if (!++cookie) ++cookie;
    notify_change( inode, FILE_ACTION_RENAMED_OLD_NAME, filter, cookie, old_name );
    notify_change( inode, FILE_ACTION_RENAMED_NEW_NAME, filter, cookie, new_name );
}

static void notify_added( struct inode *inode, mode_t mode, const char *name )
{
    notify_change( inode, FILE_ACTION_ADDED, get_name_filter( mode ) | FILE_NOTIFY_CHANGE_CREATION, 0, name );
}

/* events were lost: a request that returns no data makes the client read the whole directory again */
static void notify_overflow( struct inode *inode )
{
    struct change_record *record;
    struct dir *dir;

    LIST_FOR_EACH_ENTRY( dir, &inode->dirs, struct dir, in_entry )
    {
        while ((record = get_first_change_record( dir ))) free( record );
        fd_async_wake_up( dir->fd, ASYNC_TYPE_WAIT, STATUS_ALERTED );
    }
}

/* use kqueue events for the names in the directory? With subdirectories only FSEvents gives the right order */
static void update_use_names( struct inode *inode )
{
    struct dir *dir;

    inode->use_names = inode->all_known && inode->fd;
    LIST_FOR_EACH_ENTRY( dir, &inode->dirs, struct dir, in_entry ) if (dir->subtree) inode->use_names = 0;
    if (inode->fd) set_fd_events( inode->fd, inode->use_names ? POLLWRITE : 0 );
}

/* read the names in the directory, and report the changes unless it's the first time */
static void scan_directory( struct inode *inode, int report )
{
    struct list new_files = LIST_INIT( new_files );
    struct known_file *file, *next, *new_file;
    unsigned int i, count = 0;
    struct dirent *de;
    struct stat st;
    DIR *dir;

    if (!(dir = opendir( inode->path ))) return;

    for (i = 0; i < KNOWN_HASH_SIZE; i++)
        LIST_FOR_EACH_ENTRY( file, &inode->known[i], struct known_file, entry ) file->seen = 0;

    inode->all_known = 1;
    while ((de = readdir( dir )))
    {
        if (!strcmp( de->d_name, "." ) || !strcmp( de->d_name, ".." )) continue;
        if (++count > MAX_NAMES)
        {
            inode->all_known = 0;
            break;
        }
        if ((file = find_known_file( inode, de->d_name )))
        {
            if (!inode->has_ids || !file->dir_ino || file->dir_ino == de->d_ino)
            {
                file->dir_ino = de->d_ino;
                file->seen = 1;
                continue;
            }
            /* replaced by another file */
            if (report) notify_change( inode, FILE_ACTION_REMOVED, get_name_filter( file->mode ), 0, file->name );
            add_removed( inode, file->dir_ino );
            remove_known_file( inode, file );
        }
        if (!(file = add_known_file( inode, de->d_name, de->d_ino, DTTOIF( de->d_type )))) continue;
        if (!report) continue;
        if (!fstatat( dirfd( dir ), de->d_name, &st, AT_SYMLINK_NOFOLLOW )) update_known_file( file, &st );
        list_add_tail( &new_files, &file->scan_entry );
    }
    closedir( dir );

    if (report && inode->all_known)
    {
        for (i = 0; i < KNOWN_HASH_SIZE; i++)
        {
            LIST_FOR_EACH_ENTRY_SAFE( file, next, &inode->known[i], struct known_file, entry )
            {
                if (file->seen || strchr( file->name, '/' )) continue;
                LIST_FOR_EACH_ENTRY( new_file, &new_files, struct known_file, scan_entry )
                    if (inode->has_ids && new_file->dir_ino == file->dir_ino) break;
                if (&new_file->scan_entry != &new_files)
                {
                    notify_rename( inode, get_name_filter( file->mode ), file->name, new_file->name );
                    list_remove( &new_file->scan_entry );
                    list_init( &new_file->scan_entry );
                }
                else
                {
                    notify_change( inode, FILE_ACTION_REMOVED, get_name_filter( file->mode ), 0, file->name );
                    add_removed( inode, file->dir_ino );
                }
                remove_known_file( inode, file );
            }
        }
    }

    LIST_FOR_EACH_ENTRY_SAFE( file, next, &new_files, struct known_file, scan_entry )
    {
        notify_added( inode, file->mode, file->name );
        list_remove( &file->scan_entry );
        list_init( &file->scan_entry );
    }
}

/* called on the dispatch queue */
static void fsevents_callback( ConstFSEventStreamRef stream, void *context, size_t count, void *paths,
                               const FSEventStreamEventFlags *flags, const FSEventStreamEventId *ids )
{
    char path[PATH_MAX];
    size_t i;

    pthread_mutex_lock( &fs_event_mutex );
    for (i = 0; i < count; i++)
    {
        CFDictionaryRef dict = pCFArrayGetValueAtIndex( paths, i );
        CFStringRef str = pCFDictionaryGetValue( dict, fs_event_path_key );
        CFNumberRef num = pCFDictionaryGetValue( dict, fs_event_id_key );
        struct fs_event *event;
        long long ino = 0;

        if (!str || !pCFStringGetFileSystemRepresentation( str, path, sizeof(path) )) continue;
        if (num) pCFNumberGetValue( num, kCFNumberLongLongType, &ino );
        if (!(event = malloc( offsetof( struct fs_event, path[strlen( path ) + 1] )))) continue;
        event->inode = context;
        event->flags = flags[i];
        event->ino   = ino;
        strcpy( event->path, path );
        list_add_tail( &fs_event_list, &event->entry );
    }
    pthread_mutex_unlock( &fs_event_mutex );

    /* if the pipe is full the main loop is going to be woken up anyway */
    write( fs_event_pipe[1], "", 1 );
}

static void flush_callback( void *arg )
{
}

static void stop_stream( struct inode *inode )
{
    struct fs_event *event, *next;

    if (!inode->stream) return;
    pFSEventStreamStop( inode->stream );
    pFSEventStreamInvalidate( inode->stream );
    pFSEventStreamRelease( inode->stream );
    inode->stream = NULL;

    /* wait for a callback that is still running */
    dispatch_sync_f( fs_event_queue, NULL, flush_callback );

    pthread_mutex_lock( &fs_event_mutex );
    LIST_FOR_EACH_ENTRY_SAFE( event, next, &fs_event_list, struct fs_event, entry )
    {
        if (event->inode != inode) continue;
        list_remove( &event->entry );
        free( event );
    }
    pthread_mutex_unlock( &fs_event_mutex );
}

static int start_stream( struct inode *inode )
{
    FSEventStreamContext context = { 0, inode, NULL, NULL, NULL };
    const FSEventStreamCreateFlags flags = kFSEventStreamCreateFlagUseCFTypes | kFSEventStreamCreateFlagNoDefer |
                                           kFSEventStreamCreateFlagWatchRoot | kFSEventStreamCreateFlagFileEvents |
                                           kFSEventStreamCreateFlagUseExtendedData;
    CFArrayRef array;
    CFStringRef str;

    if (!(str = pCFStringCreateWithFileSystemRepresentation( NULL, inode->path ))) return 0;
    if ((array = pCFArrayCreate( NULL, (const void **)&str, 1, pkCFTypeArrayCallBacks )))
    {
        inode->stream = pFSEventStreamCreate( NULL, fsevents_callback, &context, array,
                                              kFSEventStreamEventIdSinceNow, 0, flags );
        pCFRelease( array );
    }
    pCFRelease( str );
    if (!inode->stream) return 0;

    pFSEventStreamSetDispatchQueue( inode->stream, fs_event_queue );
    if (pFSEventStreamStart( inode->stream )) return 1;
    stop_stream( inode );
    return 0;
}

/* get the current path of the directory. Returns 1 if it is another one than before */
static int update_path( struct inode *inode )
{
    char buffer[PATH_MAX], *path;

    if (fcntl( get_unix_fd( inode->fd ), F_GETPATH, buffer ) == -1) return 0;
    if (inode->path && !strcmp( inode->path, buffer )) return 0;
    if (!(path = strdup( buffer ))) return 0;
    free( inode->path );
    inode->path = path;
    inode->path_len = strcmp( path, "/" ) ? strlen( path ) : 0;
    return 1;
}

/* path relative to the watched directory, or NULL for the directory itself */
static const char *get_relative_name( struct inode *inode, const char *path )
{
    if (strncmp( path, inode->path, inode->path_len ) || path[inode->path_len] != '/') return NULL;
    path += inode->path_len + 1;
    return *path ? path : NULL;
}

static int is_newer( const struct timespec *time1, const struct timespec *time2 )
{
    if (time1->tv_sec != time2->tv_sec) return time1->tv_sec > time2->tv_sec;
    return time1->tv_nsec > time2->tv_nsec;
}

static int same_directory( const char *name1, const char *name2 )
{
    const char *p1 = strrchr( name1, '/' ), *p2 = strrchr( name2, '/' );
    size_t len1 = p1 ? p1 - name1 : 0, len2 = p2 ? p2 - name2 : 0;

    return len1 == len2 && !memcmp( name1, name2, len1 );
}

/* check if the file of an event exists. The old name after a change of case doesn't, although it can be opened */
static int event_file_exists( const struct fs_event *event, struct stat *st )
{
    struct attrlist attrs = { .bitmapcount = ATTR_BIT_MAP_COUNT, .commonattr = ATTR_CMN_NAME };
    struct
    {
        uint32_t        len;
        attrreference_t ref;
        char            name[NAME_MAX * 3 + 1];
    } buffer;
    const char *name, *real_name;

    if (lstat( event->path, st )) return 0;
    if (!(event->flags & kFSEventStreamEventFlagItemRenamed)) return 1;
    if (!(name = strrchr( event->path, '/' ))) return 1;
    if (getattrlist( event->path, &attrs, &buffer, sizeof(buffer), FSOPT_NOFOLLOW )) return 1;
    real_name = (const char *)&buffer.ref + buffer.ref.attr_dataoffset;
    return !strcmp( name + 1, real_name ) || strcasecmp( name + 1, real_name );
}

/* find the event for the other name of a renamed file */
static struct fs_event *find_rename_event( const struct fs_event *event, struct list *events, int exists )
{
    struct fs_event *other;
    struct stat st;

    if (!event->inode->has_ids || !event->ino) return NULL;
    if (!(event->flags & kFSEventStreamEventFlagItemRenamed)) return NULL;
    LIST_FOR_EACH_ENTRY( other, events, struct fs_event, entry )
    {
        if (other == event || other->inode != event->inode || other->ino != event->ino) continue;
        if (!(other->flags & kFSEventStreamEventFlagItemRenamed)) continue;
        if (!same_directory( event->path, other->path )) continue;
        if (event_file_exists( other, &st ) != exists) continue;
        if (exists && st.st_ino != event->ino) continue;
        return other;
    }
    return NULL;
}

static void handle_removed_file( struct inode *inode, struct fs_event *event, struct list *events, const char *name )
{
    const mode_t mode = (event->flags & kFSEventStreamEventFlagItemIsDir) ? S_IFDIR : S_IFREG;
    struct known_file *file = find_known_file( inode, name ), *target;
    struct fs_event *other;
    const char *new_name;
    struct stat st;

    if (!file)
    {
        /* already reported through the names in the directory */
        if (inode->use_names && !strchr( name, '/' )) return;
        if (was_removed( inode, event->ino )) return;
        if (event->flags & kFSEventStreamEventFlagItemCreated)  /* it only existed for a short time */
            notify_added( inode, mode, name );
        else if (inode->all_known && !strchr( name, '/' )) return;
    }

    if ((other = find_rename_event( event, events, 1 )) && (new_name = get_relative_name( inode, other->path )))
    {
        if ((target = find_known_file( inode, new_name )) && !lstat( other->path, &st ) &&
            is_replaced( inode, target, &st ))
        {
            notify_change( inode, FILE_ACTION_REMOVED, get_name_filter( target->mode ), 0, new_name );
            remove_known_file( inode, target );
            target = NULL;
        }
        if (!target)
        {
            notify_rename( inode, get_name_filter( mode ), name, new_name );
            if ((target = add_known_file( inode, new_name, 0, mode )) && !lstat( other->path, &st ))
                update_known_file( target, &st );
            if ((file = find_known_file( inode, name ))) remove_known_file( inode, file );
            return;
        }
    }

    notify_change( inode, FILE_ACTION_REMOVED, get_name_filter( mode ), 0, name );
    add_removed( inode, event->ino );
    if (file) remove_known_file( inode, file );
}

/* look for changes of all files in the directory */
static void check_all_files( struct inode *inode )
{
    struct known_file *file;
    unsigned int i, filter;
    struct stat st;
    int fd;

    scan_directory( inode, 1 );
    update_use_names( inode );

    if ((fd = open( inode->path, O_RDONLY | O_DIRECTORY | O_CLOEXEC )) == -1) return;
    for (i = 0; i < KNOWN_HASH_SIZE; i++)
    {
        LIST_FOR_EACH_ENTRY( file, &inode->known[i], struct known_file, entry )
        {
            if (strchr( file->name, '/' )) continue;
            if (fstatat( fd, file->name, &st, AT_SYMLINK_NOFOLLOW ) == -1) continue;
            if ((filter = update_known_file( file, &st )))
                notify_change( inode, FILE_ACTION_MODIFIED, filter, 0, file->name );
        }
    }
    close( fd );
}

static void handle_fs_event( struct inode *inode, struct fs_event *event, struct list *events )
{
    struct known_file *file;
    unsigned int filter;
    const char *name;
    struct stat st;

    if (event->flags & kFSEventStreamEventFlagMustScanSubDirs)  /* set for all kinds of lost events */
    {
        if (inode->use_names) check_all_files( inode );
        else notify_overflow( inode );
        return;
    }
    if (!(name = get_relative_name( inode, event->path ))) return;

    if (!event_file_exists( event, &st ))
    {
        handle_removed_file( inode, event, events, name );
        return;
    }

    if ((file = find_known_file( inode, name )) && is_replaced( inode, file, &st ))  /* replaced by another file */
    {
        notify_change( inode, FILE_ACTION_REMOVED, get_name_filter( file->mode ), 0, name );
        remove_known_file( inode, file );
        file = NULL;
    }

    if (!file)
    {
        if ((event->flags & (kFSEventStreamEventFlagItemCreated | kFSEventStreamEventFlagItemRenamed)) ||
            (inode->all_known && !strchr( name, '/' )) ||
            is_newer( &st.st_birthtimespec, &inode->start ))  /* sometimes the flag is missing */
        {
            /* reported together with the old name */
            if (find_rename_event( event, events, 0 )) return;

            notify_added( inode, st.st_mode, name );
            if ((file = add_known_file( inode, name, 0, st.st_mode ))) update_known_file( file, &st );
            if (S_ISREG( st.st_mode ) && st.st_size)
                notify_change( inode, FILE_ACTION_MODIFIED,
                               FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE, 0, name );
            return;
        }
        if (!(file = add_known_file( inode, name, 0, st.st_mode ))) return;
    }

    if (!file->stat_valid)
    {
        update_known_file( file, &st );
        filter = 0;
        if (event->flags & kFSEventStreamEventFlagItemModified)
            filter |= FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
        if (event->flags & (kFSEventStreamEventFlagItemInodeMetaMod | kFSEventStreamEventFlagItemChangeOwner |
                            kFSEventStreamEventFlagItemXattrMod | kFSEventStreamEventFlagItemFinderInfoMod))
            filter |= FILE_NOTIFY_CHANGE_ATTRIBUTES | FILE_NOTIFY_CHANGE_SECURITY;
    }
    else filter = update_known_file( file, &st );

    if (filter) notify_change( inode, FILE_ACTION_MODIFIED, filter, 0, name );
}

/* the directory or one of its parents has been moved */
static void handle_moved_directory( struct inode *inode )
{
    if (!update_path( inode )) return;
    stop_stream( inode );
    start_stream( inode );
}

static struct inode *find_event_inode( struct inode *inode )
{
    struct inode *ptr;

    LIST_FOR_EACH_ENTRY( ptr, &inode_list, struct inode, entry ) if (ptr == inode) return ptr;
    return NULL;
}

static int fs_event_get_poll_events( struct fd *fd )
{
    return POLLIN;
}

static void fs_event_poll_event( struct fd *fd, int poll_event )
{
    struct list events = LIST_INIT( events );
    struct fs_event *event, *next;
    struct inode *inode;
    char buffer[256];

    while (read( get_unix_fd( fd ), buffer, sizeof(buffer) ) > 0) /* nothing */;

    pthread_mutex_lock( &fs_event_mutex );
    list_move_tail( &events, &fs_event_list );
    pthread_mutex_unlock( &fs_event_mutex );

    LIST_FOR_EACH_ENTRY( event, &events, struct fs_event, entry )
    {
        if (!(inode = find_event_inode( event->inode ))) continue;
        if (event->flags & kFSEventStreamEventFlagRootChanged) handle_moved_directory( inode );
        else handle_fs_event( inode, event, &events );
    }

    LIST_FOR_EACH_ENTRY_SAFE( event, next, &events, struct fs_event, entry )
    {
        list_remove( &event->entry );
        free( event );
    }
}

static const struct fd_ops fs_event_fd_ops =
{
    .get_poll_events = fs_event_get_poll_events,
    .poll_event      = fs_event_poll_event,
};

static int names_get_poll_events( struct fd *fd )
{
    return POLLWRITE;
}

static void names_poll_event( struct fd *fd, int event )
{
    struct inode *inode;

    LIST_FOR_EACH_ENTRY( inode, &inode_list, struct inode, entry )
    {
        if (inode->fd != fd) continue;
        if (!inode->use_names) return;
        if (update_path( inode ))
        {
            stop_stream( inode );
            start_stream( inode );
        }
        scan_directory( inode, 1 );
        update_use_names( inode );
        return;
    }
}

static const struct fd_ops names_fd_ops =
{
    .get_poll_events = names_get_poll_events,
    .poll_event      = names_poll_event,
};

static int init_inotify( void )
{
    int fd;

    if (inotify_fd) return 1;
    if (!load_fsevents()) return 0;

    if (!fs_event_queue && !(fs_event_queue = dispatch_queue_create( "org.winehq.wineserver.fsevents", NULL )))
        return 0;

    if (fs_event_pipe[0] == -1)
    {
        if (pipe( fs_event_pipe ) == -1) return 0;
        fcntl( fs_event_pipe[0], F_SETFL, O_NONBLOCK );
        fcntl( fs_event_pipe[1], F_SETFL, O_NONBLOCK );
    }

    /* an fd that is polled keeps the server running, so it is only there while something is watched */
    if ((fd = dup( fs_event_pipe[0] )) == -1) return 0;
    if (!(inotify_fd = create_anonymous_fd( &fs_event_fd_ops, fd, NULL, 0 ))) return 0;
    set_fd_events( inotify_fd, POLLIN );
    return 1;
}

static void free_inode( struct inode *inode )
{
    if (!list_empty( &inode->dirs ))
    {
        update_use_names( inode );
        return;
    }

    stop_stream( inode );
    trim_known_files( inode, 0 );
    list_remove( &inode->entry );
    if (inode->fd) release_object( inode->fd );
    free( inode->path );
    free( inode );
}

static int has_persistent_ids( const char *path )
{
    struct attrlist attrs = { .bitmapcount = ATTR_BIT_MAP_COUNT, .volattr = ATTR_VOL_INFO | ATTR_VOL_CAPABILITIES };
    struct
    {
        uint32_t                len;
        vol_capabilities_attr_t caps;
    } buffer;
    struct statfs fs;

    /* volume attributes are only available for the root of the volume */
    if (statfs( path, &fs ) == -1) return 0;
    if (getattrlist( fs.f_mntonname, &attrs, &buffer, sizeof(buffer), 0 ) == -1) return 0;
    return (buffer.caps.valid[VOL_CAPABILITIES_FORMAT] & buffer.caps.capabilities[VOL_CAPABILITIES_FORMAT] &
            VOL_CAP_FMT_PERSISTENTOBJECTIDS) != 0;
}

static struct inode *create_inode( dev_t dev, ino_t ino, const char *path )
{
    struct inode *inode;
    unsigned int i;
    int fd;

    if (!(inode = calloc( 1, sizeof(*inode) ))) return NULL;
    list_init( &inode->dirs );
    for (i = 0; i < KNOWN_HASH_SIZE; i++) list_init( &inode->known[i] );
    list_add_tail( &inode_list, &inode->entry );
    inode->dev = dev;
    inode->ino = ino;
    clock_gettime( CLOCK_REALTIME, &inode->start );
    inode->has_ids = has_persistent_ids( path );

    /* O_EVTONLY doesn't prevent the volume from being unmounted */
    if ((fd = open( path, O_EVTONLY | O_CLOEXEC )) == -1 ||
        !(inode->fd = create_anonymous_fd( &names_fd_ops, fd, NULL, 0 )) ||
        !update_path( inode ))
    {
        free_inode( inode );
        return NULL;
    }
    return inode;
}

static int inotify_adjust_changes( struct dir *dir )
{
    int unix_fd = get_unix_fd( dir->fd );
    struct inode *inode;
    char path[PATH_MAX];
    struct stat st;

    if (!inotify_fd) return 0;
    if (dir->inode) return 1;
    if (fstat( unix_fd, &st ) == -1 || fcntl( unix_fd, F_GETPATH, path ) == -1) return 0;

    LIST_FOR_EACH_ENTRY( inode, &inode_list, struct inode, entry )
    {
        if (inode->dev != st.st_dev || inode->ino != st.st_ino) continue;
        list_add_tail( &inode->dirs, &dir->in_entry );
        dir->inode = inode;
        update_use_names( inode );
        return 1;
    }

    if (!(inode = create_inode( st.st_dev, st.st_ino, path ))) return 0;
    list_add_tail( &inode->dirs, &dir->in_entry );
    dir->inode = inode;

    /* start the events first, so that nothing is missed in between */
    set_fd_events( inode->fd, POLLWRITE );
    start_stream( inode );
    scan_directory( inode, 0 );
    update_use_names( inode );
    return 1;
}

static void dir_add_to_existing_notify( struct dir *dir )
{
}

#else

static int init_inotify( void )
{
    return 0;
}

static int inotify_adjust_changes( struct dir *dir )
{
    return 0;
}

static void free_inode( struct inode *inode )
{
    assert( 0 );
}

static void dir_add_to_existing_notify( struct dir *dir )
{
}

#endif  /* HAVE_SYS_INOTIFY_H */

struct object *create_dir_obj( struct fd *fd, unsigned int access, mode_t mode )
{
    struct dir *dir;

    dir = alloc_object( &dir_ops );
    if (!dir)
        return NULL;

    list_init( &dir->change_records );
    list_init( &dir->kernel_object );
    dir->filter = 0;
    dir->notified = 0;
    dir->want_data = 0;
    dir->inode = NULL;
    grab_object( fd );
    dir->fd = fd;
    dir->mode = mode;
    dir->uid  = ~(uid_t)0;
    dir->client_process = NULL;
    set_fd_user( fd, &dir_fd_ops, &dir->obj );

    dir_add_to_existing_notify( dir );

    return &dir->obj;
}

/* retrieve (or allocate) the client-side directory cache entry */
DECL_HANDLER(get_directory_cache_entry)
{
    struct dir *dir;
    int *free_entries;
    data_size_t free_size;

    if (!(dir = get_dir_obj( current->process, req->handle, 0 ))) return;

    if (!dir->client_process)
    {
        if ((dir->client_entry = alloc_dir_cache_entry( dir, current->process )) == -1) goto done;
        dir->client_process = (struct process *)grab_object( current->process );
    }

    if (dir->client_process == current->process) reply->entry = dir->client_entry;
    else set_error( STATUS_SHARING_VIOLATION );

done:  /* allow freeing entries even on failure */
    free_size = get_reply_max_size();
    free_entries = get_free_dir_cache_entries( current->process, &free_size );
    if (free_entries) set_reply_data_ptr( free_entries, free_size );

    release_object( dir );
}

/* enable change notifications for a directory */
DECL_HANDLER(read_directory_changes)
{
    struct dir *dir;
    struct async *async;

    if (!req->filter)
    {
        set_error(STATUS_INVALID_PARAMETER);
        return;
    }

    dir = get_dir_obj( current->process, req->async.handle, 0 );
    if (!dir)
        return;

    /* requests don't timeout */
    if (!(async = create_async( dir->fd, current, &req->async, NULL ))) goto end;
    fd_queue_async( dir->fd, async, ASYNC_TYPE_WAIT );

    /* assign it once */
    if (!dir->filter)
    {
        init_inotify();
        insert_change( dir );
        dir->filter = req->filter;
        dir->subtree = req->subtree;
        dir->want_data = req->want_data;
    }

    /* if there's already a change in the queue, send it */
    if (!list_empty( &dir->change_records ))
        fd_async_wake_up( dir->fd, ASYNC_TYPE_WAIT, STATUS_ALERTED );

    /* setup the real notification */
    if (!inotify_adjust_changes( dir ))
        dnotify_adjust_changes( dir );

    set_error(STATUS_PENDING);

    release_object( async );
end:
    release_object( dir );
}

DECL_HANDLER(read_change)
{
    struct change_record *record, *next;
    struct dir *dir;
    struct list events;
    char *data, *event;
    int size = 0;

    dir = get_dir_obj( current->process, req->handle, 0 );
    if (!dir)
        return;

    list_init( &events );
    list_move_tail( &events, &dir->change_records );
    release_object( dir );

    if (list_empty( &events ))
    {
        set_error( STATUS_NO_DATA_DETECTED );
        return;
    }

    LIST_FOR_EACH_ENTRY( record, &events, struct change_record, entry )
    {
        size += (offsetof(struct filesystem_event, name[record->event.len])
                + sizeof(int)-1) / sizeof(int) * sizeof(int);
    }

    if (size > get_reply_max_size())
        set_error( STATUS_BUFFER_TOO_SMALL );
    else if ((data = mem_alloc( size )) != NULL)
    {
        event = data;
        LIST_FOR_EACH_ENTRY( record, &events, struct change_record, entry )
        {
            data_size_t len = offsetof( struct filesystem_event, name[record->event.len] );

            /* FIXME: rename events are sometimes reported as delete/create */
            if (record->event.action == FILE_ACTION_RENAMED_OLD_NAME)
            {
                struct list *elem = list_next( &events, &record->entry );
                if (elem)
                    next = LIST_ENTRY(elem, struct change_record, entry);

                if (elem && next->cookie == record->cookie)
                    next->cookie = 0;
                else
                    record->event.action = FILE_ACTION_REMOVED;
            }
            else if (record->event.action == FILE_ACTION_RENAMED_NEW_NAME && record->cookie)
                record->event.action = FILE_ACTION_ADDED;

            memcpy( event, &record->event, len );
            event += len;
            if (len % sizeof(int))
            {
                memset( event, 0, sizeof(int) - len % sizeof(int) );
                event += sizeof(int) - len % sizeof(int);
            }
        }
        set_reply_data_ptr( data, size );
    }

    LIST_FOR_EACH_ENTRY_SAFE( record, next, &events, struct change_record, entry )
    {
        list_remove( &record->entry );
        free( record );
    }
}
