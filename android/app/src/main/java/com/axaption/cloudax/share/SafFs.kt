package com.axaption.cloudax.share

import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import android.provider.DocumentsContract.Document
import android.webkit.MimeTypeMap

class FsError(val status: Int, message: String) : Exception(message)

data class Doc(val id: String, val name: String, val mime: String, val size: Long, val modified: Long) {
    val dir get() = mime == Document.MIME_TYPE_DIR
}

/**
 * File operations inside one folder the user granted through the system
 * folder picker (Storage Access Framework). Paths are "/a/b" relative to that
 * folder; nothing outside it can be reached.
 */
class SafFs(private val context: Context) {
    private val cr get() = context.contentResolver

    fun validName(name: String) {
        if (name.isEmpty() || name.length > 240) throw FsError(400, "Invalid name length")
        if (name == "." || name == "..") throw FsError(400, "Invalid name")
        if (name.any { it.code < 0x20 || it in "/\\:*?\"<>|" }) throw FsError(400, "Name contains characters that aren't allowed")
    }

    fun root(tree: Uri): Doc {
        val id = DocumentsContract.getTreeDocumentId(tree)
        return Doc(id, "", Document.MIME_TYPE_DIR, 0, 0)
    }

    fun children(tree: Uri, parentId: String): List<Doc> {
        val uri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, parentId)
        val cols = arrayOf(Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED)
        val out = ArrayList<Doc>()
        try {
            cr.query(uri, cols, null, null, null)?.use { c ->
                while (c.moveToNext()) {
                    out += Doc(c.getString(0), c.getString(1) ?: continue, c.getString(2) ?: "", if (c.isNull(3)) 0 else c.getLong(3), if (c.isNull(4)) 0 else c.getLong(4))
                }
            }
        } catch (e: SecurityException) {
            throw FsError(403, "Access to this folder was withdrawn. Add it again on the phone.")
        }
        return out
    }

    /** Walks the path one component at a time; returns null if something is missing. */
    fun resolve(tree: Uri, path: String): Doc? {
        if (!path.startsWith("/")) throw FsError(400, "Path must start with /")
        var cur = root(tree)
        for (part in path.split('/').filter { it.isNotEmpty() }) {
            validName(part)
            if (!cur.dir) return null
            cur = children(tree, cur.id).find { it.name == part } ?: return null
        }
        return cur
    }

    fun require(tree: Uri, path: String): Doc = resolve(tree, path) ?: throw FsError(404, "Not found")

    fun uri(tree: Uri, doc: Doc): Uri = DocumentsContract.buildDocumentUriUsingTree(tree, doc.id)

    fun mimeFor(name: String): String =
        MimeTypeMap.getSingleton().getMimeTypeFromExtension(name.substringAfterLast('.', "").lowercase()) ?: "application/octet-stream"

    fun create(tree: Uri, parent: Doc, name: String, dir: Boolean): Doc {
        validName(name)
        if (children(tree, parent.id).any { it.name == name }) throw FsError(409, "Something with that name already exists")
        val mime = if (dir) Document.MIME_TYPE_DIR else mimeFor(name)
        val created = DocumentsContract.createDocument(cr, uri(tree, parent), mime, name) ?: throw FsError(500, "Could not create $name")
        return Doc(DocumentsContract.getDocumentId(created), name, mime, 0, System.currentTimeMillis())
    }

    fun rename(tree: Uri, doc: Doc, parent: Doc, name: String) {
        validName(name)
        if (children(tree, parent.id).any { it.name == name }) throw FsError(409, "Something with that name already exists")
        DocumentsContract.renameDocument(cr, uri(tree, doc), name) ?: throw FsError(500, "Rename failed")
    }

    fun delete(tree: Uri, doc: Doc) {
        if (!DocumentsContract.deleteDocument(cr, uri(tree, doc))) throw FsError(500, "Delete failed")
    }
}
