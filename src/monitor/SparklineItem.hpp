// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QtCore/QVariantList>
#include <QtGui/QColor>
#include <QtQuick/QQuickItem>

namespace tinexus::monitor {

class SparklineItem : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QVariantList series READ series WRITE setSeries NOTIFY seriesChanged)
    Q_PROPERTY(QVariantList secondarySeries READ secondarySeries WRITE setSecondarySeries NOTIFY secondarySeriesChanged)
    Q_PROPERTY(qreal maxValue READ maxValue WRITE setMaxValue NOTIFY maxValueChanged)
    Q_PROPERTY(QColor strokeColor READ strokeColor WRITE setStrokeColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor secondaryColor READ secondaryColor WRITE setSecondaryColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor fillTopColor READ fillTopColor WRITE setFillTopColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor fillBottomColor READ fillBottomColor WRITE setFillBottomColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor gridColor READ gridColor WRITE setGridColor NOTIFY appearanceChanged)
    Q_PROPERTY(int gridLines READ gridLines WRITE setGridLines NOTIFY appearanceChanged)
    Q_PROPERTY(qreal lineWidth READ lineWidth WRITE setLineWidth NOTIFY appearanceChanged)

public:
    explicit SparklineItem(QQuickItem* parent = nullptr);

    QVariantList series() const { return m_series; }
    void setSeries(const QVariantList& v);

    QVariantList secondarySeries() const { return m_secondarySeries; }
    void setSecondarySeries(const QVariantList& v);

    qreal maxValue() const { return m_maxValue; }
    void setMaxValue(qreal v);

    QColor strokeColor() const { return m_strokeColor; }
    void setStrokeColor(const QColor& c);

    QColor secondaryColor() const { return m_secondaryColor; }
    void setSecondaryColor(const QColor& c);

    QColor fillTopColor() const { return m_fillTopColor; }
    void setFillTopColor(const QColor& c);

    QColor fillBottomColor() const { return m_fillBottomColor; }
    void setFillBottomColor(const QColor& c);

    QColor gridColor() const { return m_gridColor; }
    void setGridColor(const QColor& c);

    int gridLines() const { return m_gridLines; }
    void setGridLines(int count);

    qreal lineWidth() const { return m_lineWidth; }
    void setLineWidth(qreal w);

signals:
    void seriesChanged();
    void secondarySeriesChanged();
    void maxValueChanged();
    void appearanceChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;

private:
    QVariantList m_series;
    QVariantList m_secondarySeries;
    qreal m_maxValue{100.0};
    QColor m_strokeColor{QStringLiteral("#4E88EB")};
    QColor m_secondaryColor{QStringLiteral("#FBBF24")};
    QColor m_fillTopColor{QColor(78, 136, 235, 70)};
    QColor m_fillBottomColor{QColor(78, 136, 235, 8)};
    QColor m_gridColor{QColor(255, 255, 255, 20)};
    int m_gridLines{0};
    qreal m_lineWidth{1.8};
};

} // namespace tinexus::monitor
