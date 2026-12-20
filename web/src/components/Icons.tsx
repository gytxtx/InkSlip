import {
  ArrowUp,
  BookOpen,
  Bookmark,
  Check,
  ChevronDown,
  Clock,
  CloudSun,
  Cpu,
  Download,
  Ellipsis,
  Eye,
  File,
  FileText,
  Folder,
  FolderPlus,
  Image,
  LayoutGrid,
  Lock,
  LogOut,
  Monitor,
  Moon,
  Power,
  RefreshCw,
  RotateCcw,
  Search,
  SlidersHorizontal,
  SquarePen,
  Sun,
  Trash2,
  Type,
  Upload,
  Wifi,
  X,
  type LucideProps,
} from 'lucide-preact';
import type { ComponentType } from 'preact';

interface IconProps {
  size?: number;
  strokeWidth?: number;
}

function wrap(Comp: ComponentType<LucideProps>) {
  return ({ size = 16, strokeWidth = 1.8 }: IconProps) => (
    <Comp size={size} strokeWidth={strokeWidth} aria-hidden="true" />
  );
}

export const IconBookOpen = wrap(BookOpen);
export const IconGrid = wrap(LayoutGrid);
export const IconFolder = wrap(Folder);
export const IconFolderPlus = wrap(FolderPlus);
export const IconType = wrap(Type);
export const IconSliders = wrap(SlidersHorizontal);
export const IconWifi = wrap(Wifi);
export const IconUpload = wrap(Upload);
export const IconDownload = wrap(Download);
export const IconRefresh = wrap(RefreshCw);
export const IconClock = wrap(Clock);
export const IconSearch = wrap(Search);
export const IconTrash = wrap(Trash2);
export const IconEdit = wrap(SquarePen);
export const IconEye = wrap(Eye);
export const IconRotateCcw = wrap(RotateCcw);
export const IconArrowUp = wrap(ArrowUp);
export const IconCloudSun = wrap(CloudSun);
export const IconSun = wrap(Sun);
export const IconMoon = wrap(Moon);
export const IconCheck = wrap(Check);
export const IconFileText = wrap(FileText);
export const IconFile = wrap(File);
export const IconLock = wrap(Lock);
export const IconCpu = wrap(Cpu);
export const IconX = wrap(X);
export const IconMore = wrap(Ellipsis);
export const IconBookmark = wrap(Bookmark);
export const IconMonitor = wrap(Monitor);
export const IconImage = wrap(Image);
export const IconPower = wrap(Power);
export const IconLogOut = wrap(LogOut);
export const IconChevronDown = wrap(ChevronDown);
