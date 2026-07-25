#pragma once

#include "document/TextSlice.h"

#include <QMimeData>

class TextSliceMimeData final : public QMimeData {
public:
    explicit TextSliceMimeData(TextSlice slice);

    bool isMaterialized() const;
    int textLength() const;
    const TextSlice& textSlice() const;
    QStringList formats() const override;
    bool hasFormat(const QString& mimeType) const override;

protected:
    QVariant retrieveData(const QString& mimeType, QVariant::Type preferredType) const override;

private:
    const QString& materializedText() const;

private:
    TextSlice m_slice;
    mutable QString m_text;
    mutable bool m_materialized = false;
};

bool setClipboardTextSlice(TextSlice slice);
