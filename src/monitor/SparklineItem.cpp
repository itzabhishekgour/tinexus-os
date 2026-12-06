// SPDX-License-Identifier: GPL-2.0-or-later
#include "SparklineItem.hpp"

#include <QtQuick/QSGFlatColorMaterial>
#include <QtQuick/QSGGeometry>
#include <QtQuick/QSGGeometryNode>
#include <QtQuick/QSGNode>
#include <QtQuick/QSGVertexColorMaterial>
#include <algorithm>
#include <cmath>
#include <memory>

namespace tinexus::monitor {

namespace {

void setPremulVertex(QSGGeometry::ColoredPoint2D& v, float x, float y, const QColor& c) {
    const float a = static_cast<float>(c.alphaF());
    v.set(x, y,
          static_cast<unsigned char>(std::clamp(c.redF() * a * 255.0f, 0.0f, 255.0f)),
          static_cast<unsigned char>(std::clamp(c.greenF() * a * 255.0f, 0.0f, 255.0f)),
          static_cast<unsigned char>(std::clamp(c.blueF() * a * 255.0f, 0.0f, 255.0f)),
          static_cast<unsigned char>(std::clamp(a * 255.0f, 0.0f, 255.0f)));
}

void buildSeriesCurve(const QVariantList& data,
                      float w,
                      float h,
                      double maxVal,
                      std::vector<QPointF>& outPts) {
    outPts.clear();
    const int n = static_cast<int>(data.size());
    if (n < 2 || maxVal <= 0.0 || w <= 1.0f || h <= 2.0f) {
        return;
    }
    const double step = static_cast<double>(w) / 59.0;
    const float pad = 2.0f;
    const float usableH = std::max(1.0f, h - pad * 2.0f);
    outPts.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double val = std::clamp(data[i].toDouble(), 0.0, maxVal);
        const float px = static_cast<float>((60 - n + i) * step);
        const float py = h - static_cast<float>((val / maxVal) * static_cast<double>(usableH)) - pad;
        outPts.emplace_back(px, py);
    }
}

void updateStrokeRibbon(QSGGeometryNode* node,
                        const std::vector<QPointF>& pts,
                        float halfW,
                        const QColor& color) {
    QSGGeometry* geom = node->geometry();
    auto* mat = static_cast<QSGFlatColorMaterial*>(node->material());
    if (mat && mat->color() != color) {
        mat->setColor(color);
        node->markDirty(QSGNode::DirtyMaterial);
    }
    if (pts.size() < 2) {
        if (geom->vertexCount() != 0) {
            geom->allocate(0);
            node->markDirty(QSGNode::DirtyGeometry);
        }
        return;
    }

    const int count = static_cast<int>(pts.size());
    geom->allocate(count * 2);
    auto* v = geom->vertexDataAsPoint2D();
    for (int i = 0; i < count; ++i) {
        const QPointF p = pts[static_cast<size_t>(i)];
        QPointF dir;
        if (i == 0) {
            dir = pts[1] - pts[0];
        } else if (i == count - 1) {
            dir = pts[static_cast<size_t>(i)] - pts[static_cast<size_t>(i - 1)];
        } else {
            dir = pts[static_cast<size_t>(i + 1)] - pts[static_cast<size_t>(i - 1)];
        }
        const double len = std::hypot(dir.x(), dir.y());
        QPointF nrm(0.0, -1.0);
        if (len > 1e-5) {
            nrm = QPointF(-dir.y() / len, dir.x() / len);
        }
        const float nx = static_cast<float>(nrm.x()) * halfW;
        const float ny = static_cast<float>(nrm.y()) * halfW;
        v[i * 2].set(static_cast<float>(p.x()) + nx, static_cast<float>(p.y()) + ny);
        v[i * 2 + 1].set(static_cast<float>(p.x()) - nx, static_cast<float>(p.y()) - ny);
    }
    node->markDirty(QSGNode::DirtyGeometry);
}

struct GraphNodes final : public QSGNode {
    QSGGeometryNode* gridNode{nullptr};
    QSGGeometryNode* fillNode{nullptr};
    QSGGeometryNode* secLineNode{nullptr};
    QSGGeometryNode* lineNode{nullptr};
};

QSGGeometryNode* makeFlatNode(unsigned int drawingMode) {
    auto node = std::make_unique<QSGGeometryNode>();
    auto geom = std::make_unique<QSGGeometry>(QSGGeometry::defaultAttributes_Point2D(), 0);
    geom->setDrawingMode(drawingMode);
    node->setGeometry(geom.release());
    node->setFlag(QSGNode::OwnsGeometry);
    auto mat = std::make_unique<QSGFlatColorMaterial>();
    node->setMaterial(mat.release());
    node->setFlag(QSGNode::OwnsMaterial);
    return node.release();
}

QSGGeometryNode* makeVertexColorNode(unsigned int drawingMode) {
    auto node = std::make_unique<QSGGeometryNode>();
    auto geom = std::make_unique<QSGGeometry>(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
    geom->setDrawingMode(drawingMode);
    node->setGeometry(geom.release());
    node->setFlag(QSGNode::OwnsGeometry);
    auto mat = std::make_unique<QSGVertexColorMaterial>();
    node->setMaterial(mat.release());
    node->setFlag(QSGNode::OwnsMaterial);
    return node.release();
}

} // namespace

SparklineItem::SparklineItem(QQuickItem* parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
}

void SparklineItem::setSeries(const QVariantList& v) {
    m_series = v;
    emit seriesChanged();
    if (isVisible()) update();
}

void SparklineItem::setSecondarySeries(const QVariantList& v) {
    m_secondarySeries = v;
    emit secondarySeriesChanged();
    if (isVisible()) update();
}

void SparklineItem::setMaxValue(qreal v) {
    if (!qFuzzyCompare(m_maxValue, v)) {
        m_maxValue = v;
        emit maxValueChanged();
        if (isVisible()) update();
    }
}

void SparklineItem::setStrokeColor(const QColor& c) {
    if (m_strokeColor != c) {
        m_strokeColor = c;
        emit appearanceChanged();
        if (isVisible()) update();
    }
}

void SparklineItem::setSecondaryColor(const QColor& c) {
    if (m_secondaryColor != c) {
        m_secondaryColor = c;
        emit appearanceChanged();
        if (isVisible()) update();
    }
}

void SparklineItem::setFillTopColor(const QColor& c) {
    if (m_fillTopColor != c) {
        m_fillTopColor = c;
        emit appearanceChanged();
        if (isVisible()) update();
    }
}

void SparklineItem::setFillBottomColor(const QColor& c) {
    if (m_fillBottomColor != c) {
        m_fillBottomColor = c;
        emit appearanceChanged();
        if (isVisible()) update();
    }
}

void SparklineItem::setGridColor(const QColor& c) {
    if (m_gridColor != c) {
        m_gridColor = c;
        emit appearanceChanged();
        if (isVisible()) update();
    }
}

void SparklineItem::setGridLines(int count) {
    if (m_gridLines != count) {
        m_gridLines = std::max(0, count);
        emit appearanceChanged();
        if (isVisible()) update();
    }
}

void SparklineItem::setLineWidth(qreal w) {
    if (!qFuzzyCompare(m_lineWidth, w)) {
        m_lineWidth = std::max<qreal>(0.5, w);
        emit appearanceChanged();
        if (isVisible()) update();
    }
}

QSGNode* SparklineItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
    auto* root = static_cast<GraphNodes*>(oldNode);
    if (!root) {
        auto created = std::make_unique<GraphNodes>();
        created->gridNode = makeFlatNode(QSGGeometry::DrawLines);
        created->fillNode = makeVertexColorNode(QSGGeometry::DrawTriangleStrip);
        created->secLineNode = makeFlatNode(QSGGeometry::DrawTriangleStrip);
        created->lineNode = makeFlatNode(QSGGeometry::DrawTriangleStrip);
        created->appendChildNode(created->gridNode);
        created->appendChildNode(created->fillNode);
        created->appendChildNode(created->secLineNode);
        created->appendChildNode(created->lineNode);
        root = created.release();
    }

    const float w = static_cast<float>(width());
    const float h = static_cast<float>(height());

    // 1. Horizontal grid lines
    {
        QSGGeometry* gGeom = root->gridNode->geometry();
        auto* gMat = static_cast<QSGFlatColorMaterial*>(root->gridNode->material());
        if (gMat && gMat->color() != m_gridColor) {
            gMat->setColor(m_gridColor);
            root->gridNode->markDirty(QSGNode::DirtyMaterial);
        }
        if (m_gridLines > 0 && w > 1.0f && h > 2.0f) {
            const int totalLines = m_gridLines + 1; // top..bottom ticks matching Y axis
            gGeom->allocate(totalLines * 2);
            auto* v = gGeom->vertexDataAsPoint2D();
            for (int g = 0; g < totalLines; ++g) {
                const float gy = std::round(((h - 2.0f) / static_cast<float>(m_gridLines)) * static_cast<float>(g)) + 1.0f;
                v[g * 2].set(0.0f, gy);
                v[g * 2 + 1].set(w, gy);
            }
            root->gridNode->markDirty(QSGNode::DirtyGeometry);
        } else if (gGeom->vertexCount() != 0) {
            gGeom->allocate(0);
            root->gridNode->markDirty(QSGNode::DirtyGeometry);
        }
    }

    // 2. Primary series gradient fill & anti-aliased ribbon stroke
    std::vector<QPointF> pts;
    buildSeriesCurve(m_series, w, h, m_maxValue, pts);

    {
        QSGGeometry* fGeom = root->fillNode->geometry();
        if (pts.size() >= 2) {
            const int cnt = static_cast<int>(pts.size());
            fGeom->allocate(cnt * 2);
            auto* v = fGeom->vertexDataAsColoredPoint2D();
            for (int i = 0; i < cnt; ++i) {
                const float px = static_cast<float>(pts[static_cast<size_t>(i)].x());
                const float py = static_cast<float>(pts[static_cast<size_t>(i)].y());
                setPremulVertex(v[i * 2], px, py, m_fillTopColor);
                setPremulVertex(v[i * 2 + 1], px, h, m_fillBottomColor);
            }
            root->fillNode->markDirty(QSGNode::DirtyGeometry);
        } else if (fGeom->vertexCount() != 0) {
            fGeom->allocate(0);
            root->fillNode->markDirty(QSGNode::DirtyGeometry);
        }
    }

    const float halfW = static_cast<float>(m_lineWidth * 0.5);
    updateStrokeRibbon(root->lineNode, pts, halfW, m_strokeColor);

    // 3. Optional secondary stroke (Write / Upload)
    std::vector<QPointF> secPts;
    buildSeriesCurve(m_secondarySeries, w, h, m_maxValue, secPts);
    updateStrokeRibbon(root->secLineNode, secPts, std::max(0.45f, halfW * 0.85f), m_secondaryColor);

    return root;
}

} // namespace tinexus::monitor
