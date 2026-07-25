/****************************************************************************
** Meta object code from reading C++ file 'EditorSession.h'
**
** Created by: The Qt Meta Object Compiler version 67 (Qt 5.15.1)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include <memory>
#include "../../../src/session/EditorSession.h"
#include <QtCore/qbytearray.h>
#include <QtCore/qmetatype.h>
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'EditorSession.h' doesn't include <QObject>."
#elif Q_MOC_OUTPUT_REVISION != 67
#error "This file was generated using the moc from 5.15.1. It"
#error "cannot be used with the include files from this version of Qt."
#error "(The moc has changed too much.)"
#endif

QT_BEGIN_MOC_NAMESPACE
QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
struct qt_meta_stringdata_EditorSession_t {
    QByteArrayData data[55];
    char stringdata0[748];
};
#define QT_MOC_LITERAL(idx, ofs, len) \
    Q_STATIC_BYTE_ARRAY_DATA_HEADER_INITIALIZER_WITH_OFFSET(len, \
    qptrdiff(offsetof(qt_meta_stringdata_EditorSession_t, stringdata0) + ofs \
        - idx * sizeof(QByteArrayData)) \
    )
static const qt_meta_stringdata_EditorSession_t qt_meta_stringdata_EditorSession = {
    {
QT_MOC_LITERAL(0, 0, 13), // "EditorSession"
QT_MOC_LITERAL(1, 14, 16), // "repaintRequested"
QT_MOC_LITERAL(2, 31, 0), // ""
QT_MOC_LITERAL(3, 32, 13), // "cursorChanged"
QT_MOC_LITERAL(4, 46, 16), // "selectionChanged"
QT_MOC_LITERAL(5, 63, 13), // "scrollChanged"
QT_MOC_LITERAL(6, 77, 20), // "scrollSummaryChanged"
QT_MOC_LITERAL(7, 98, 12), // "dirtyChanged"
QT_MOC_LITERAL(8, 111, 15), // "filePathChanged"
QT_MOC_LITERAL(9, 127, 22), // "multiSelectModeChanged"
QT_MOC_LITERAL(10, 150, 14), // "loadingChanged"
QT_MOC_LITERAL(11, 165, 13), // "searchChanged"
QT_MOC_LITERAL(12, 179, 14), // "historyChanged"
QT_MOC_LITERAL(13, 194, 13), // "errorOccurred"
QT_MOC_LITERAL(14, 208, 7), // "message"
QT_MOC_LITERAL(15, 216, 13), // "copySelection"
QT_MOC_LITERAL(16, 230, 12), // "cutSelection"
QT_MOC_LITERAL(17, 243, 9), // "pasteText"
QT_MOC_LITERAL(18, 253, 4), // "text"
QT_MOC_LITERAL(19, 258, 18), // "pasteFromClipboard"
QT_MOC_LITERAL(20, 277, 15), // "deleteSelection"
QT_MOC_LITERAL(21, 293, 4), // "undo"
QT_MOC_LITERAL(22, 298, 4), // "redo"
QT_MOC_LITERAL(23, 303, 14), // "clearSelection"
QT_MOC_LITERAL(24, 318, 8), // "findText"
QT_MOC_LITERAL(25, 327, 5), // "query"
QT_MOC_LITERAL(26, 333, 9), // "endSearch"
QT_MOC_LITERAL(27, 343, 8), // "findNext"
QT_MOC_LITERAL(28, 352, 12), // "findPrevious"
QT_MOC_LITERAL(29, 365, 14), // "replaceCurrent"
QT_MOC_LITERAL(30, 380, 11), // "replacement"
QT_MOC_LITERAL(31, 392, 10), // "replaceAll"
QT_MOC_LITERAL(32, 403, 8), // "fileName"
QT_MOC_LITERAL(33, 412, 8), // "filePath"
QT_MOC_LITERAL(34, 421, 5), // "dirty"
QT_MOC_LITERAL(35, 427, 6), // "cursor"
QT_MOC_LITERAL(36, 434, 13), // "EditorCursor*"
QT_MOC_LITERAL(37, 448, 15), // "multiSelectMode"
QT_MOC_LITERAL(38, 464, 12), // "hasSelection"
QT_MOC_LITERAL(39, 477, 7), // "canUndo"
QT_MOC_LITERAL(40, 485, 7), // "canRedo"
QT_MOC_LITERAL(41, 493, 21), // "maximumDocumentLength"
QT_MOC_LITERAL(42, 515, 7), // "loading"
QT_MOC_LITERAL(43, 523, 17), // "searchResultCount"
QT_MOC_LITERAL(44, 541, 18), // "currentSearchIndex"
QT_MOC_LITERAL(45, 560, 13), // "searchSummary"
QT_MOC_LITERAL(46, 574, 24), // "maximumSearchQueryLength"
QT_MOC_LITERAL(47, 599, 13), // "canReplaceAll"
QT_MOC_LITERAL(48, 613, 15), // "replaceAllLimit"
QT_MOC_LITERAL(49, 629, 16), // "replaceAllStatus"
QT_MOC_LITERAL(50, 646, 22), // "verticalScrollPosition"
QT_MOC_LITERAL(51, 669, 18), // "verticalScrollSize"
QT_MOC_LITERAL(52, 688, 24), // "horizontalScrollPosition"
QT_MOC_LITERAL(53, 713, 20), // "horizontalScrollSize"
QT_MOC_LITERAL(54, 734, 13) // "scrollSummary"

    },
    "EditorSession\0repaintRequested\0\0"
    "cursorChanged\0selectionChanged\0"
    "scrollChanged\0scrollSummaryChanged\0"
    "dirtyChanged\0filePathChanged\0"
    "multiSelectModeChanged\0loadingChanged\0"
    "searchChanged\0historyChanged\0errorOccurred\0"
    "message\0copySelection\0cutSelection\0"
    "pasteText\0text\0pasteFromClipboard\0"
    "deleteSelection\0undo\0redo\0clearSelection\0"
    "findText\0query\0endSearch\0findNext\0"
    "findPrevious\0replaceCurrent\0replacement\0"
    "replaceAll\0fileName\0filePath\0dirty\0"
    "cursor\0EditorCursor*\0multiSelectMode\0"
    "hasSelection\0canUndo\0canRedo\0"
    "maximumDocumentLength\0loading\0"
    "searchResultCount\0currentSearchIndex\0"
    "searchSummary\0maximumSearchQueryLength\0"
    "canReplaceAll\0replaceAllLimit\0"
    "replaceAllStatus\0verticalScrollPosition\0"
    "verticalScrollSize\0horizontalScrollPosition\0"
    "horizontalScrollSize\0scrollSummary"
};
#undef QT_MOC_LITERAL

static const uint qt_meta_data_EditorSession[] = {

 // content:
       8,       // revision
       0,       // classname
       0,    0, // classinfo
      26,   14, // methods
      22,  184, // properties
       0,    0, // enums/sets
       0,    0, // constructors
       0,       // flags
      12,       // signalCount

 // signals: name, argc, parameters, tag, flags
       1,    0,  144,    2, 0x06 /* Public */,
       3,    0,  145,    2, 0x06 /* Public */,
       4,    0,  146,    2, 0x06 /* Public */,
       5,    0,  147,    2, 0x06 /* Public */,
       6,    0,  148,    2, 0x06 /* Public */,
       7,    0,  149,    2, 0x06 /* Public */,
       8,    0,  150,    2, 0x06 /* Public */,
       9,    0,  151,    2, 0x06 /* Public */,
      10,    0,  152,    2, 0x06 /* Public */,
      11,    0,  153,    2, 0x06 /* Public */,
      12,    0,  154,    2, 0x06 /* Public */,
      13,    1,  155,    2, 0x06 /* Public */,

 // methods: name, argc, parameters, tag, flags
      15,    0,  158,    2, 0x02 /* Public */,
      16,    0,  159,    2, 0x02 /* Public */,
      17,    1,  160,    2, 0x02 /* Public */,
      19,    0,  163,    2, 0x02 /* Public */,
      20,    0,  164,    2, 0x02 /* Public */,
      21,    0,  165,    2, 0x02 /* Public */,
      22,    0,  166,    2, 0x02 /* Public */,
      23,    0,  167,    2, 0x02 /* Public */,
      24,    1,  168,    2, 0x02 /* Public */,
      26,    0,  171,    2, 0x02 /* Public */,
      27,    0,  172,    2, 0x02 /* Public */,
      28,    0,  173,    2, 0x02 /* Public */,
      29,    2,  174,    2, 0x02 /* Public */,
      31,    2,  179,    2, 0x02 /* Public */,

 // signals: parameters
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void, QMetaType::QString,   14,

 // methods: parameters
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void, QMetaType::QString,   18,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void, QMetaType::QString,   25,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void, QMetaType::QString, QMetaType::QString,   25,   30,
    QMetaType::Void, QMetaType::QString, QMetaType::QString,   25,   30,

 // properties: name, type, flags
      32, QMetaType::QString, 0x00495001,
      33, QMetaType::QString, 0x00495001,
      34, QMetaType::Bool, 0x00495001,
      35, 0x80000000 | 36, 0x00095409,
      37, QMetaType::Bool, 0x00495103,
      38, QMetaType::Bool, 0x00495001,
      39, QMetaType::Bool, 0x00495001,
      40, QMetaType::Bool, 0x00495001,
      41, QMetaType::Int, 0x00095401,
      42, QMetaType::Bool, 0x00495001,
      43, QMetaType::Int, 0x00495001,
      44, QMetaType::Int, 0x00495001,
      45, QMetaType::QString, 0x00495001,
      46, QMetaType::Int, 0x00095401,
      47, QMetaType::Bool, 0x00495001,
      48, QMetaType::Int, 0x00095401,
      49, QMetaType::QString, 0x00495001,
      50, QMetaType::QReal, 0x00495103,
      51, QMetaType::QReal, 0x00495001,
      52, QMetaType::QReal, 0x00495103,
      53, QMetaType::QReal, 0x00495001,
      54, QMetaType::QString, 0x00495001,

 // properties: notify_signal_id
       6,
       6,
       5,
       0,
       7,
       2,
      10,
      10,
       0,
       8,
       9,
       9,
       9,
       0,
       9,
       0,
       9,
       3,
       3,
       3,
       3,
       4,

       0        // eod
};

void EditorSession::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    if (_c == QMetaObject::InvokeMetaMethod) {
        auto *_t = static_cast<EditorSession *>(_o);
        Q_UNUSED(_t)
        switch (_id) {
        case 0: _t->repaintRequested(); break;
        case 1: _t->cursorChanged(); break;
        case 2: _t->selectionChanged(); break;
        case 3: _t->scrollChanged(); break;
        case 4: _t->scrollSummaryChanged(); break;
        case 5: _t->dirtyChanged(); break;
        case 6: _t->filePathChanged(); break;
        case 7: _t->multiSelectModeChanged(); break;
        case 8: _t->loadingChanged(); break;
        case 9: _t->searchChanged(); break;
        case 10: _t->historyChanged(); break;
        case 11: _t->errorOccurred((*reinterpret_cast< const QString(*)>(_a[1]))); break;
        case 12: _t->copySelection(); break;
        case 13: _t->cutSelection(); break;
        case 14: _t->pasteText((*reinterpret_cast< const QString(*)>(_a[1]))); break;
        case 15: _t->pasteFromClipboard(); break;
        case 16: _t->deleteSelection(); break;
        case 17: _t->undo(); break;
        case 18: _t->redo(); break;
        case 19: _t->clearSelection(); break;
        case 20: _t->findText((*reinterpret_cast< const QString(*)>(_a[1]))); break;
        case 21: _t->endSearch(); break;
        case 22: _t->findNext(); break;
        case 23: _t->findPrevious(); break;
        case 24: _t->replaceCurrent((*reinterpret_cast< const QString(*)>(_a[1])),(*reinterpret_cast< const QString(*)>(_a[2]))); break;
        case 25: _t->replaceAll((*reinterpret_cast< const QString(*)>(_a[1])),(*reinterpret_cast< const QString(*)>(_a[2]))); break;
        default: ;
        }
    } else if (_c == QMetaObject::IndexOfMethod) {
        int *result = reinterpret_cast<int *>(_a[0]);
        {
            using _t = void (EditorSession::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorSession::repaintRequested)) {
                *result = 0;
                return;
            }
        }
        {
            using _t = void (EditorSession::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorSession::cursorChanged)) {
                *result = 1;
                return;
            }
        }
        {
            using _t = void (EditorSession::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorSession::selectionChanged)) {
                *result = 2;
                return;
            }
        }
        {
            using _t = void (EditorSession::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorSession::scrollChanged)) {
                *result = 3;
                return;
            }
        }
        {
            using _t = void (EditorSession::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorSession::scrollSummaryChanged)) {
                *result = 4;
                return;
            }
        }
        {
            using _t = void (EditorSession::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorSession::dirtyChanged)) {
                *result = 5;
                return;
            }
        }
        {
            using _t = void (EditorSession::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorSession::filePathChanged)) {
                *result = 6;
                return;
            }
        }
        {
            using _t = void (EditorSession::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorSession::multiSelectModeChanged)) {
                *result = 7;
                return;
            }
        }
        {
            using _t = void (EditorSession::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorSession::loadingChanged)) {
                *result = 8;
                return;
            }
        }
        {
            using _t = void (EditorSession::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorSession::searchChanged)) {
                *result = 9;
                return;
            }
        }
        {
            using _t = void (EditorSession::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorSession::historyChanged)) {
                *result = 10;
                return;
            }
        }
        {
            using _t = void (EditorSession::*)(const QString & );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorSession::errorOccurred)) {
                *result = 11;
                return;
            }
        }
    }
#ifndef QT_NO_PROPERTIES
    else if (_c == QMetaObject::ReadProperty) {
        auto *_t = static_cast<EditorSession *>(_o);
        Q_UNUSED(_t)
        void *_v = _a[0];
        switch (_id) {
        case 0: *reinterpret_cast< QString*>(_v) = _t->fileName(); break;
        case 1: *reinterpret_cast< QString*>(_v) = _t->filePath(); break;
        case 2: *reinterpret_cast< bool*>(_v) = _t->isDirty(); break;
        case 3: *reinterpret_cast< EditorCursor**>(_v) = _t->cursor(); break;
        case 4: *reinterpret_cast< bool*>(_v) = _t->multiSelectMode(); break;
        case 5: *reinterpret_cast< bool*>(_v) = _t->hasSelection(); break;
        case 6: *reinterpret_cast< bool*>(_v) = _t->canUndo(); break;
        case 7: *reinterpret_cast< bool*>(_v) = _t->canRedo(); break;
        case 8: *reinterpret_cast< int*>(_v) = _t->maximumDocumentLength(); break;
        case 9: *reinterpret_cast< bool*>(_v) = _t->isLoading(); break;
        case 10: *reinterpret_cast< int*>(_v) = _t->searchResultCount(); break;
        case 11: *reinterpret_cast< int*>(_v) = _t->currentSearchIndex(); break;
        case 12: *reinterpret_cast< QString*>(_v) = _t->searchSummary(); break;
        case 13: *reinterpret_cast< int*>(_v) = _t->maximumSearchQueryLength(); break;
        case 14: *reinterpret_cast< bool*>(_v) = _t->canReplaceAll(); break;
        case 15: *reinterpret_cast< int*>(_v) = _t->replaceAllLimit(); break;
        case 16: *reinterpret_cast< QString*>(_v) = _t->replaceAllStatus(); break;
        case 17: *reinterpret_cast< qreal*>(_v) = _t->verticalScrollPosition(); break;
        case 18: *reinterpret_cast< qreal*>(_v) = _t->verticalScrollSize(); break;
        case 19: *reinterpret_cast< qreal*>(_v) = _t->horizontalScrollPosition(); break;
        case 20: *reinterpret_cast< qreal*>(_v) = _t->horizontalScrollSize(); break;
        case 21: *reinterpret_cast< QString*>(_v) = _t->scrollSummary(); break;
        default: break;
        }
    } else if (_c == QMetaObject::WriteProperty) {
        auto *_t = static_cast<EditorSession *>(_o);
        Q_UNUSED(_t)
        void *_v = _a[0];
        switch (_id) {
        case 4: _t->setMultiSelectMode(*reinterpret_cast< bool*>(_v)); break;
        case 17: _t->setVerticalScrollPosition(*reinterpret_cast< qreal*>(_v)); break;
        case 19: _t->setHorizontalScrollPosition(*reinterpret_cast< qreal*>(_v)); break;
        default: break;
        }
    } else if (_c == QMetaObject::ResetProperty) {
    }
#endif // QT_NO_PROPERTIES
}

QT_INIT_METAOBJECT const QMetaObject EditorSession::staticMetaObject = { {
    QMetaObject::SuperData::link<QObject::staticMetaObject>(),
    qt_meta_stringdata_EditorSession.data,
    qt_meta_data_EditorSession,
    qt_static_metacall,
    nullptr,
    nullptr
} };


const QMetaObject *EditorSession::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->dynamicMetaObject() : &staticMetaObject;
}

void *EditorSession::qt_metacast(const char *_clname)
{
    if (!_clname) return nullptr;
    if (!strcmp(_clname, qt_meta_stringdata_EditorSession.stringdata0))
        return static_cast<void*>(this);
    return QObject::qt_metacast(_clname);
}

int EditorSession::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QObject::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        if (_id < 26)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 26;
    } else if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 26)
            *reinterpret_cast<int*>(_a[0]) = -1;
        _id -= 26;
    }
#ifndef QT_NO_PROPERTIES
    else if (_c == QMetaObject::ReadProperty || _c == QMetaObject::WriteProperty
            || _c == QMetaObject::ResetProperty || _c == QMetaObject::RegisterPropertyMetaType) {
        qt_static_metacall(this, _c, _id, _a);
        _id -= 22;
    } else if (_c == QMetaObject::QueryPropertyDesignable) {
        _id -= 22;
    } else if (_c == QMetaObject::QueryPropertyScriptable) {
        _id -= 22;
    } else if (_c == QMetaObject::QueryPropertyStored) {
        _id -= 22;
    } else if (_c == QMetaObject::QueryPropertyEditable) {
        _id -= 22;
    } else if (_c == QMetaObject::QueryPropertyUser) {
        _id -= 22;
    }
#endif // QT_NO_PROPERTIES
    return _id;
}

// SIGNAL 0
void EditorSession::repaintRequested()
{
    QMetaObject::activate(this, &staticMetaObject, 0, nullptr);
}

// SIGNAL 1
void EditorSession::cursorChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 1, nullptr);
}

// SIGNAL 2
void EditorSession::selectionChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 2, nullptr);
}

// SIGNAL 3
void EditorSession::scrollChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 3, nullptr);
}

// SIGNAL 4
void EditorSession::scrollSummaryChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 4, nullptr);
}

// SIGNAL 5
void EditorSession::dirtyChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 5, nullptr);
}

// SIGNAL 6
void EditorSession::filePathChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 6, nullptr);
}

// SIGNAL 7
void EditorSession::multiSelectModeChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 7, nullptr);
}

// SIGNAL 8
void EditorSession::loadingChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 8, nullptr);
}

// SIGNAL 9
void EditorSession::searchChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 9, nullptr);
}

// SIGNAL 10
void EditorSession::historyChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 10, nullptr);
}

// SIGNAL 11
void EditorSession::errorOccurred(const QString & _t1)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))) };
    QMetaObject::activate(this, &staticMetaObject, 11, _a);
}
QT_WARNING_POP
QT_END_MOC_NAMESPACE
