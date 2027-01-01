import Foundation
import CoreGraphics

enum SetPointerTarget: Equatable {
    case song(UInt64)
    case add
}

struct SetPointerPress {
    enum Mode {
        case pending
        case scrolling
        case reordering
        case cancelled
    }

    let token = UUID()
    let target: SetPointerTarget?
    let initialScrollOffset: CGFloat
    var mode: Mode = .pending
    var translation: CGSize = .zero
    var pointer: CGPoint

    mutating func update(translation: CGSize, pointer: CGPoint, threshold: CGFloat) {
        self.translation = translation
        self.pointer = pointer
        if mode == .pending,
           translation.width * translation.width + translation.height * translation.height > threshold * threshold {
            mode = .scrolling
        }
    }
}
